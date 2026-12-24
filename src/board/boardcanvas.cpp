#include "board/boardcanvas.h"

#include "board/picturecache.h"
#include "board/shapes.h"

#include <QClipboard>
#include <QCursor>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGTextNode>
#include <QSGTexture>
#include <QSGVertexColorMaterial>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>

namespace scrapbook {
namespace {

constexpr double kMinZoom = 0.1, kMaxZoom = 8;
constexpr double kDragStart = 4;    // pixels before a press becomes a drag
constexpr double kReach = 6;        // pixels a click may miss by
constexpr double kHandleReach = 8;
constexpr double kBoxGap = 9;       // more than the reach, so outlines can still be grabbed; pixels between a selection and its box
constexpr double kBuildBudgetMs = 8;   // first build of a board, per frame
constexpr double kDetailBudgetMs = 4;  // refining curves after a zoom, per frame
constexpr qint64 kUploadBudget = 4 << 20; // bytes of pictures per frame, after the first
// Text is laid out at this pixel size and then scaled, here and in
// BoardCanvasView.qml, so both always break and space it identically.
constexpr int kTextBase = 32;
const QString kMimeType = QStringLiteral("application/x-scrapbook-elements+json");

QPointF asPoint(QSizeF s) { return {s.width(), s.height()}; }

// Unlike QRectF's own, these do not ignore flat or point-sized boxes.
QRectF joined(const QRectF &a, const QRectF &b)
{
    return {QPointF(std::min(a.left(), b.left()), std::min(a.top(), b.top())),
            QPointF(std::max(a.right(), b.right()), std::max(a.bottom(), b.bottom()))};
}
bool encloses(const QRectF &outer, const QRectF &inner)
{
    return inner.left() >= outer.left() && inner.right() <= outer.right()
        && inner.top() >= outer.top() && inner.bottom() <= outer.bottom();
}
bool holds(const QRectF &r, QPointF p) { return encloses(r, QRectF(p, p)); }
bool touch(const QRectF &a, const QRectF &b)
{
    return a.left() <= b.right() && b.left() <= a.right() && a.top() <= b.bottom() && b.top() <= a.bottom();
}
QRectF boundsOf(const QList<Element> &elements)
{
    if (elements.isEmpty())
        return {};
    QRectF box = elements.first().bounds();
    for (const Element &e : elements)
        box = joined(box, e.bounds());
    return box;
}

void layOut(QTextDocument &doc, const QString &text, const QString &family)
{
    doc.setUndoRedoEnabled(false);
    doc.setDocumentMargin(0);
    QFont font = family.isEmpty() ? QGuiApplication::font() : QFont(family);
    font.setPixelSize(kTextBase);
    doc.setDefaultFont(font);
    QTextOption option;
    option.setWrapMode(QTextOption::NoWrap);
    option.setUseDesignMetrics(true);
    doc.setDefaultTextOption(option);
    doc.setPlainText(text);
}

QSizeF measured(const QString &text, double fontSize, const QString &family)
{
    QTextDocument doc;
    layOut(doc, text, family);
    // Kept within what a document accepts, so that no text is ever refused for its size.
    constexpr double most = 5e6;
    const QSizeF size = QSizeF(doc.idealWidth(), doc.size().height()) * (fontSize / kTextBase);
    return size.boundedTo(QSizeF(most, most));
}

// Notes have long lines, which would run far off the board as they are.
QString wrapped(const QString &text, double width, double fontSize, const QString &family)
{
    QTextDocument doc;
    layOut(doc, text, family);
    doc.setTextWidth(width * kTextBase / fontSize);
    QTextOption option = doc.defaultTextOption();
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    doc.setDefaultTextOption(option);
    doc.size(); // lays it out
    QStringList lines;
    for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
        if (block.layout()->lineCount() == 0)
            lines.append(block.text());
        for (int i = 0; i < block.layout()->lineCount(); ++i) {
            const QTextLine line = block.layout()->lineAt(i);
            QString part = block.text().sliced(line.textStart(), line.textLength());
            if (i + 1 < block.layout()->lineCount())
                while (part.endsWith(u' '))
                    part.chop(1);
            lines.append(part);
        }
    }
    return lines.join(u'\n');
}

QPointF snappedEnd(QPointF from, QPointF to, Element::Type type)
{
    QPointF d = to - from;
    if (type == Element::Rect) {
        const double side = std::max(std::abs(d.x()), std::abs(d.y()));
        return from + QPointF(std::copysign(side, d.x()), std::copysign(side, d.y()));
    }
    constexpr double step = std::numbers::pi / 12;
    const double angle = std::round(std::atan2(d.y(), d.x()) / step) * step;
    const double length = std::hypot(d.x(), d.y());
    return from + QPointF(std::cos(angle), std::sin(angle)) * length;
}

// Text has one size, and a stretched picture is a spoilt one, also among other things.
bool growsEvenly(const QList<Element> &elements)
{
    return (elements.size() == 1 && elements.first().type == Element::Text)
        || std::ranges::find(elements, Element::Picture, &Element::type) != elements.end();
}

// How far a picture can shrink: still easy to grab, and never thinner than a unit.
double smallest(QSizeF size, double zoom)
{
    const double thin = std::min(size.width(), size.height()), wide = std::max(size.width(), size.height());
    return std::min(1.0, std::max(24 / zoom / wide, 1 / thin));
}

QCursor eraserCursor()
{
    static const QCursor cursor = [] {
        const double dpr = qGuiApp->devicePixelRatio();
        QPixmap pixmap(QSize(20, 20) * dpr);
        pixmap.setDevicePixelRatio(dpr);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(60, 60, 60, 220), 1.4));
        p.setBrush(QColor(255, 255, 255, 170));
        p.drawEllipse(QRectF(4, 4, 12, 12));
        p.end();
        return QCursor(pixmap, 10, 10);
    }();
    return cursor;
}

// ---- scene graph nodes, used only while the interface thread waits in updatePaintNode

class MeshNode : public QSGGeometryNode
{
public:
    explicit MeshNode(bool batched)
    {
        setFlags(OwnsGeometry | OwnsMaterial | OwnedByParent);
        auto *material = new QSGVertexColorMaterial;
        // Things that change every frame must not make the whole board upload again.
        material->setFlag(QSGMaterial::NoBatching, !batched);
        setMaterial(material);
    }
    void setMesh(const Mesh &mesh)
    {
        auto *g = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(),
                                  int(mesh.vertices.size()), int(mesh.indices.size()));
        g->setDrawingMode(QSGGeometry::DrawTriangles);
        if (!mesh.indices.empty()) {
            std::memcpy(g->vertexData(), mesh.vertices.data(), mesh.vertices.size() * sizeof(mesh.vertices[0]));
            std::memcpy(g->indexData(), mesh.indices.data(), mesh.indices.size() * sizeof(quint16));
        }
        setGeometry(g);
        markDirty(DirtyGeometry);
    }
};

void clear(QSGNode *node)
{
    while (QSGNode *child = node->firstChild()) {
        node->removeChildNode(child);
        delete child;
    }
}

struct Look {
    QColor line;
    QColor fill;
    QString family;
    double detail; // device pixels per board unit
    // Of a picture only.
    QSGTexture *texture = nullptr; // none while it is being read
    bool seeThrough = false;
    QString problem = {};
};

// A thin edge around a picture, or with a fill the place where one will be.
Mesh pictureFrame(const QRectF &r, const QColor &line, const QColor &fill, double detail)
{
    Mesh mesh;
    const auto add = [&](QPointF p, const QColor &c, double alpha) {
        QSGGeometry::ColoredPoint2D v{};
        const double a = c.alphaF() * alpha;
        const auto channel = [&](int value) { return uchar(std::lround(value * a)); };
        v.set(float(p.x()), float(p.y()), channel(c.red()), channel(c.green()), channel(c.blue()), channel(255));
        mesh.vertices.push_back(v);
    };
    constexpr int steps = 6; // per corner
    constexpr int count = 4 * (steps + 1);
    const double pixel = 1 / detail;
    const double radius = std::min(r.width(), r.height()) * PictureCache::Rounding;
    const QPointF corners[] = {r.bottomRight() + QPointF(-radius, -radius), r.bottomLeft() + QPointF(radius, -radius),
                               r.topLeft() + QPointF(radius, radius), r.topRight() + QPointF(-radius, radius)};
    const bool filled = fill.alpha() > 0;
    for (int i = 0; i < count; ++i) {
        const double a = std::numbers::pi / 2 * (i / (steps + 1) + double(i % (steps + 1)) / steps);
        const QPointF out(std::cos(a), std::sin(a));
        const QPointF p = corners[i / (steps + 1)] + out * radius;
        add(p + out * pixel / 2, line, 0);
        add(p - out * pixel / 2, line, 1);
        add(p - out * pixel, line, 1);
        add(p - out * pixel * 2, filled ? fill : line, filled ? 1 : 0);
    }
    const auto at = [](int i, int ring) { return quint16((i % count) * 4 + ring); };
    for (int i = 0; i < count; ++i) {
        for (int ring = 0; ring < 3; ++ring)
            for (const quint16 k : {at(i, ring), at(i, ring + 1), at(i + 1, ring),
                                    at(i, ring + 1), at(i + 1, ring + 1), at(i + 1, ring)})
                mesh.indices.push_back(k);
        if (filled && i > 1)
            for (const quint16 k : {at(0, 3), at(i - 1, 3), at(i, 3)})
                mesh.indices.push_back(k);
    }
    return mesh;
}

bool drawnAsCurves(const Element &e, double detail) { return e.fontSize * detail > 90; }

class ElementNode : public QSGNode
{
public:
    ElementNode() { setFlag(OwnedByParent); }

    void build(QQuickWindow *window, const Element &e, const Look &look, bool batched)
    {
        clear(this);
        detail = look.detail;
        if (e.type == Element::Picture) {
            buildPicture(window, e, look, batched);
            return;
        }
        if (e.type == Element::Text) {
            auto *place = new QSGTransformNode;
            place->setFlag(OwnedByParent);
            QMatrix4x4 matrix;
            matrix.translate(float(e.pos.x()), float(e.pos.y()));
            matrix.scale(float(e.fontSize / kTextBase));
            place->setMatrix(matrix);
            QTextDocument doc;
            layOut(doc, e.text, look.family);
            QSGTextNode *text = window->createTextNode();
            text->setFlag(OwnedByParent);
            text->setColor(look.line);
            // Distance fields go soft when very large; curves stay sharp.
            text->setRenderType(drawnAsCurves(e, detail) ? QSGTextNode::CurveRendering : QSGTextNode::QtRendering);
            text->addTextDocument({}, &doc);
            place->appendChildNode(text);
            appendChildNode(place);
            return;
        }
        for (Mesh &mesh : tessellate(e, look.line, look.fill, look.detail)) {
            for (auto &v : mesh.vertices) {
                v.x += float(e.pos.x());
                v.y += float(e.pos.y());
            }
            auto *node = new MeshNode(batched);
            node->setMesh(mesh);
            appendChildNode(node);
        }
    }

    bool outOfDate(const Element &e, double wanted) const
    {
        if (e.type == Element::Text)
            return drawnAsCurves(e, detail) != drawnAsCurves(e, wanted);
        return std::abs(std::log2(detail / wanted)) > 0.25;
    }

    double detail = 1;

private:
    void buildPicture(QQuickWindow *window, const Element &e, const Look &look, bool batched)
    {
        const QRectF box = e.bounds();
        const auto faint = [&](double alpha) {
            QColor c = look.line;
            c.setAlphaF(float(c.alphaF() * alpha));
            return c;
        };
        if (look.texture) {
            QSGImageNode *image = window->createImageNode();
            image->setFlag(OwnedByParent);
            image->setTexture(look.texture);
            image->setRect(box);
            image->setFiltering(QSGTexture::Linear);
            image->setMipmapFiltering(QSGTexture::Linear);
            auto *fade = new QSGOpacityNode;
            fade->setFlag(OwnedByParent);
            fade->setOpacity(look.line.alphaF()); // the eraser is on it
            fade->appendChildNode(image);
            appendChildNode(fade);
            if (look.seeThrough)
                return;
        }
        auto *frame = new MeshNode(batched);
        frame->setMesh(pictureFrame(box, faint(0.2), look.texture ? QColor(Qt::transparent) : faint(0.06), detail));
        appendChildNode(frame);
        if (look.texture || look.problem.isEmpty())
            return;
        QTextDocument doc;
        layOut(doc, look.problem, look.family);
        const QSizeF size(doc.idealWidth(), doc.size().height());
        const double scale = std::min({16.0 / kTextBase, box.width() * 0.8 / size.width(), box.height() * 0.8 / size.height()});
        auto *place = new QSGTransformNode;
        place->setFlag(OwnedByParent);
        QMatrix4x4 matrix;
        matrix.translate(float(box.center().x() - size.width() * scale / 2), float(box.center().y() - size.height() * scale / 2));
        matrix.scale(float(scale));
        place->setMatrix(matrix);
        QSGTextNode *text = window->createTextNode();
        text->setFlag(OwnedByParent);
        text->setColor(faint(0.6));
        text->addTextDocument({}, &doc);
        place->appendChildNode(text);
        appendChildNode(place);
    }
};

struct Entry {
    ElementNode *node = nullptr;
    QRectF bounds;
    bool stale = true;
    int stamp = 0;
};

struct Shown {
    std::shared_ptr<QSGTexture> texture;
    bool seeThrough = false;
};

class CanvasNode : public QSGNode
{
public:
    CanvasNode()
    {
        for (QSGNode *n : {static_cast<QSGNode *>(&view), static_cast<QSGNode *>(&scene),
                           static_cast<QSGNode *>(&floating), static_cast<QSGNode *>(&overlay)})
            n->setFlag(OwnedByParent, false);
        appendChildNode(&view);
        view.appendChildNode(&scene);
        view.appendChildNode(&floating);
        appendChildNode(&overlay);
    }
    ~CanvasNode() override
    {
        dropAll();
        clear(&floating);
        view.removeAllChildNodes();
        removeAllChildNodes();
    }
    void drop(Entry &entry)
    {
        if (entry.node && entry.node->parent())
            scene.removeChildNode(entry.node);
        delete entry.node;
        entry.node = nullptr;
    }
    void dropAll()
    {
        for (Entry &entry : entries)
            drop(entry);
        entries.clear();
    }

    QSGTransformNode view;
    QSGNode scene;
    QSGTransformNode floating;
    MeshNode overlay{false};
    QHash<QString, Entry> entries;
    QHash<QString, Shown> pictures; // by file name; nodes in the scene point at these
    QList<Element> near;            // pictures in the culled area
    QRectF culled;
    int stamp = 0;
    bool unfinished = false;
};

// Thin lines and handles in item coordinates.
struct OverlayMesh {
    Mesh mesh;
    double pixel; // one device pixel

    quint16 add(double x, double y, const QColor &c, double alpha)
    {
        const double a = c.alphaF() * alpha;
        QSGGeometry::ColoredPoint2D v{};
        const auto channel = [&](int value) { return uchar(std::lround(value * a)); };
        v.set(float(x), float(y), channel(c.red()), channel(c.green()), channel(c.blue()), channel(255));
        mesh.vertices.push_back(v);
        return quint16(mesh.vertices.size() - 1);
    }
    void quad(int a, int b, int c, int d)
    {
        for (int i : {a, b, c, b, d, c})
            mesh.indices.push_back(quint16(i));
    }
    void fill(const QRectF &r, const QColor &c, double alpha)
    {
        if (mesh.vertices.size() > 60000)
            return; // thousands of boxes are a blur anyway
        const int a = add(r.left(), r.top(), c, alpha), b = add(r.right(), r.top(), c, alpha);
        const int d = add(r.left(), r.bottom(), c, alpha), e = add(r.right(), r.bottom(), c, alpha);
        quad(a, b, d, e);
    }
    void frame(const QRectF &box, const QColor &c, double alpha)
    {
        const auto snap = [&](double v) { return std::round(v / pixel) * pixel; };
        const QRectF r(QPointF(snap(box.left()), snap(box.top())), QPointF(snap(box.right()), snap(box.bottom())));
        const double w = pixel * std::max(1.0, std::round(1 / pixel));
        fill({r.left(), r.top(), r.width(), w}, c, alpha);
        fill({r.left(), r.bottom() - w, r.width(), w}, c, alpha);
        fill({r.left(), r.top() + w, w, r.height() - 2 * w}, c, alpha);
        fill({r.right() - w, r.top() + w, w, r.height() - 2 * w}, c, alpha);
    }
    void disc(QPointF p, double radius, const QColor &c)
    {
        constexpr int n = 24;
        const int centre = add(p.x(), p.y(), c, 1);
        int in = 0, out = 0;
        for (int i = 0; i <= n; ++i) {
            const double a = 2 * std::numbers::pi * i / n;
            const QPointF d(std::cos(a), std::sin(a));
            const QPointF q = p + d * (radius - pixel / 2), o = p + d * (radius + pixel / 2);
            const int nextIn = add(q.x(), q.y(), c, 1), nextOut = add(o.x(), o.y(), c, 0);
            if (i) {
                for (int k : {centre, in, nextIn})
                    mesh.indices.push_back(quint16(k));
                quad(in, out, nextIn, nextOut);
            }
            in = nextIn;
            out = nextOut;
        }
    }
};

}

BoardCanvas::BoardCanvas(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setFlag(ItemIsFocusScope, false);
    setClip(true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);
    m_settle.setSingleShot(true);
    m_settle.setInterval(150);
    connect(&m_settle, &QTimer::timeout, this, [this] { m_detail = m_zoom; update(); });
    connect(this, &BoardCanvas::editableChanged, this, [this] {
        if (!m_editable) {
            cancelGesture();
            if (m_editingText)
                endText();
        }
        updateCursor();
    });
    connect(this, &BoardCanvas::selectionChanged, this, &QQuickItem::update);
    connect(this, &BoardCanvas::pictureFolderChanged, this, [this] {
        m_pictures.reset();
        m_reset = m_floatChanged = true;
        update();
    });
    setUpPictures();
    updateCursor();
}

BoardCanvas::~BoardCanvas() = default;

// ---- document

void BoardCanvas::setDocument(BoardDocument *document)
{
    if (m_document == document)
        return;
    if (m_document) {
        finish();
        disconnect(m_document, nullptr, this, nullptr);
    }
    m_document = document;
    if (document) {
        connect(document, &BoardDocument::changed, this, &BoardCanvas::onDocumentChanged);
        connect(document, &BoardDocument::loaded, this, &BoardCanvas::onLoaded);
        connect(document, &QObject::destroyed, this, &BoardCanvas::onLoaded);
    }
    onLoaded();
    emit documentChanged();
}

void BoardCanvas::onLoaded()
{
    cancelGesture();
    if (m_editingText) {
        // The text belonged to what was on the board before; just close the editor.
        m_editingText = false;
        emit finishTextRequested();
        m_hidden.clear();
    }
    select({});
    m_touched.clear();
    m_reset = m_orderChanged = true;
    update();
}

void BoardCanvas::onDocumentChanged(const QSet<QString> &ids)
{
    // Our own edits end the gesture first, so this is someone else, such as undo.
    if ((m_gesture == Moving || m_gesture == Resizing || m_gesture == Pressed)
        && ids.intersects(m_selection))
        cancelGesture();
    QSet<QString> gone;
    if (!m_selection.isEmpty() || !m_fading.isEmpty()) {
        QSet<QString> alive;
        if (m_document) {
            for (const Element &e : m_document->elements())
                if (ids.contains(e.id))
                    alive.insert(e.id);
        }
        gone = ids - alive;
    }
    m_fading -= gone;
    m_touched += ids;
    m_orderChanged = true;
    if (m_selection.intersects(gone))
        select(m_selection - gone);
    update();
}

const Element *BoardCanvas::singleSelected() const
{
    return m_selection.size() == 1 && m_document ? m_document->find(*m_selection.cbegin()) : nullptr;
}

void BoardCanvas::select(const QSet<QString> &ids)
{
    if (ids == m_selection)
        return;
    m_selection = ids;
    if (const Element *e = singleSelected(); e && e->type != Element::Picture) {
        const int thickness = e->type == Element::Text ? m_thickness : e->thickness;
        const bool filled = e->type == Element::Rect ? e->filled : m_filled;
        if (m_color != e->color || m_thickness != thickness || m_filled != filled) {
            m_color = e->color;
            m_thickness = thickness;
            m_filled = filled;
            emit styleChanged();
        }
    }
    emit selectionChanged();
}

QRectF BoardCanvas::selectionBounds() const
{
    if (m_gesture == Moving)
        return m_boxBefore.translated(m_floatOffset);
    if (m_gesture == Resizing)
        return m_boxNow;
    QRectF box;
    bool first = true;
    if (m_document && !m_selection.isEmpty()) {
        for (const Element &e : m_document->elements()) {
            if (!m_selection.contains(e.id))
                continue;
            box = first ? e.bounds() : joined(box, e.bounds());
            first = false;
        }
    }
    return box;
}

void BoardCanvas::addAndSelect(const QList<Element> &elements)
{
    if (!m_document || elements.isEmpty())
        return;
    QSet<QString> ids;
    for (const Element &e : elements)
        ids.insert(e.id);
    m_document->add(elements);
    setTool(Select);
    select(ids);
}

// ---- properties

void BoardCanvas::setTool(Tool tool)
{
    if (tool == m_tool)
        return;
    finish();
    if (tool != Select)
        select({});
    if (tool == m_tool)
        return; // finishing may already have changed it
    m_tool = tool;
    updateCursor();
    emit toolChanged();
}

template <typename Change> void BoardCanvas::restyle(Change change)
{
    emit styleChanged();
    if (!m_document || !m_editable || m_selection.isEmpty())
        return;
    endGesture();
    QList<Element> changed;
    for (const Element &e : m_document->elements()) {
        if (!m_selection.contains(e.id) || e.type == Element::Picture)
            continue; // a picture has no style
        Element next = e;
        change(next);
        if (next != e)
            changed.append(next);
    }
    if (!changed.isEmpty())
        m_document->update(changed);
}

void BoardCanvas::setColor(int color)
{
    if (color < 0 || color >= Element::ColorCount)
        return;
    m_color = color;
    m_textElement.color = Element::Color(color);
    restyle([&](Element &e) { e.color = Element::Color(color); });
}

void BoardCanvas::setThickness(int thickness)
{
    if (thickness < 0 || thickness > 2)
        return;
    m_thickness = thickness;
    restyle([&](Element &e) {
        if (e.type != Element::Text)
            e.thickness = thickness;
    });
}

void BoardCanvas::setFilled(bool filled)
{
    m_filled = filled;
    restyle([&](Element &e) {
        if (e.type == Element::Rect)
            e.filled = filled;
    });
}

void BoardCanvas::setPalette(const QList<QColor> &palette)
{
    if (palette == m_palette)
        return;
    m_palette = palette;
    m_recolored = true;
    update();
    emit paletteChanged();
}

void BoardCanvas::setAccent(const QColor &accent)
{
    if (accent == m_accent)
        return;
    m_accent = accent;
    update();
    emit paletteChanged();
}

void BoardCanvas::setFontFamily(const QString &family)
{
    if (family == m_fontFamily)
        return;
    m_fontFamily = family;
    m_recolored = true;
    update();
    emit paletteChanged();
}

QColor BoardCanvas::lineColor(const Element &e) const
{
    const int color = e.type == Element::Picture ? Element::Ink : e.color;
    QColor c = color < m_palette.size() ? m_palette[color] : QColor(0x2f, 0x2a, 0x26);
    if (m_fading.contains(e.id))
        c.setAlphaF(c.alphaF() * 0.25f);
    return c;
}

QColor BoardCanvas::fillColor(const Element &e) const
{
    QColor c = lineColor(e);
    c.setAlphaF(c.alphaF() * 0.2f);
    return c;
}

// ---- view

QPointF BoardCanvas::toBoard(QPointF item) const { return (item - m_offset) / m_zoom; }
QPointF BoardCanvas::toItem(QPointF board) const { return board * m_zoom + m_offset; }

void BoardCanvas::applyView(QPointF offset, qreal zoom)
{
    if (offset == m_offset && zoom == m_zoom)
        return;
    if (zoom != m_zoom) {
        m_settle.start();
        // During long zooms, do not let detail drift too far from what is shown.
        if (zoom > m_detail * 2 || zoom < m_detail / 2)
            m_detail = zoom;
    }
    m_offset = offset;
    m_zoom = zoom;
    update();
    emit viewChanged();
}

void BoardCanvas::zoomAt(QPointF item, qreal factor)
{
    if (!std::isfinite(factor) || factor <= 0)
        return;
    const QPointF anchor = toBoard(item);
    double zoom = std::clamp(m_zoom * factor, kMinZoom, kMaxZoom);
    if (std::abs(zoom - 1) < 0.01)
        zoom = 1; // steps in and out would otherwise never quite return
    applyView(item - anchor * zoom, zoom);
}

void BoardCanvas::zoomBy(qreal factor) { zoomAt({width() / 2, height() / 2}, factor); }

void BoardCanvas::resetView()
{
    m_viewRequest = ViewRequest::Reset;
    fulfilViewRequest();
}

void BoardCanvas::zoomToFit()
{
    m_viewRequest = ViewRequest::Fit;
    fulfilViewRequest();
}

void BoardCanvas::fulfilViewRequest()
{
    if (m_viewRequest == ViewRequest::None || width() <= 0 || height() <= 0)
        return; // asked for again once there is a size
    const QRectF box = m_document ? boundsOf(m_document->elements()) : QRectF();
    double zoom = 1;
    if (m_viewRequest == ViewRequest::Fit) {
        constexpr double margin = 48;
        zoom = std::clamp(std::min(std::max(width() - 2 * margin, 1.0) / std::max(box.width(), 1.0),
                                   std::max(height() - 2 * margin, 1.0) / std::max(box.height(), 1.0)),
                          kMinZoom, 1.0);
    }
    m_viewRequest = ViewRequest::None;
    m_detail = zoom;
    applyView(QPointF(width(), height()) / 2 - box.center() * zoom, zoom);
}

void BoardCanvas::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    // What is in the middle stays there, so the drawing glides along when room is made.
    if (!before.isEmpty() && !now.isEmpty() && now.size() != before.size() && m_gesture == NoGesture)
        applyView(m_offset + QPointF(now.width() - before.width(), now.height() - before.height()) / 2, m_zoom);
    fulfilViewRequest();
    update();
}

// ---- finding things

const Element *BoardCanvas::hitTest(QPointF board) const
{
    if (!m_document)
        return nullptr;
    const auto &all = m_document->elements();
    for (auto it = all.crbegin(); it != all.crend(); ++it)
        if (it->hit(board, kReach / m_zoom))
            return &*it;
    return nullptr;
}

std::vector<std::pair<BoardCanvas::Handle, QPointF>> BoardCanvas::handles() const
{
    std::vector<std::pair<Handle, QPointF>> out;
    if (m_selection.isEmpty() || !m_editable || m_tool != Select || m_editingText
        || m_gesture == Moving || m_gesture == Banding)
        return out;
    const Element *one = m_gesture == Resizing && m_floating.size() == 1 ? &m_floating.first() : singleSelected();
    if (one && one->type == Element::Arrow) {
        out.emplace_back(Tail, toItem(one->pos));
        out.emplace_back(Tip, toItem(one->pos + asPoint(one->size)));
        return out;
    }
    const QRectF box = selectionBounds();
    if (box.width() <= 0 && box.height() <= 0)
        return out; // a dot has no size to change
    const QRectF r = QRectF(toItem(box.topLeft()), toItem(box.bottomRight())).adjusted(-kBoxGap, -kBoxGap, kBoxGap, kBoxGap);
    const QPointF c = r.center();
    if (box.width() > 0 && box.height() > 0) {
        out = {{TopLeft, r.topLeft()}, {TopRight, r.topRight()},
               {BottomRight, r.bottomRight()}, {BottomLeft, r.bottomLeft()}};
    }
    const bool evenly = one ? one->type == Element::Text || one->type == Element::Picture
                            : std::ranges::any_of(m_document->elements(), [&](const Element &e) {
                                  return e.type == Element::Picture && m_selection.contains(e.id);
                              });
    if (evenly)
        return out; // only from its corners
    // Middle handles would crowd a small box.
    if (box.width() > 0 && box.height() > 0) {
        if (r.width() > 60)
            out.insert(out.end(), {{Top, {c.x(), r.top()}}, {Bottom, {c.x(), r.bottom()}}});
        if (r.height() > 60)
            out.insert(out.end(), {{Right, {r.right(), c.y()}}, {Left, {r.left(), c.y()}}});
    } else if (box.width() > 0) {
        out = {{Right, {r.right(), c.y()}}, {Left, {r.left(), c.y()}}};
    } else {
        out = {{Top, {c.x(), r.top()}}, {Bottom, {c.x(), r.bottom()}}};
    }
    return out;
}

BoardCanvas::Handle BoardCanvas::handleAt(QPointF item) const
{
    Handle best = NoHandle;
    double nearest = kHandleReach;
    for (const auto &[handle, at] : handles()) {
        const double away = std::hypot(at.x() - item.x(), at.y() - item.y());
        if (away < nearest) {
            nearest = away;
            best = handle;
        }
    }
    return best;
}

// ---- gestures

Element BoardCanvas::newElement(Element::Type type, QPointF pos) const
{
    Element e;
    e.id = newElementId();
    e.type = type;
    e.pos = pos;
    e.color = Element::Color(m_color);
    e.thickness = m_thickness;
    e.filled = type == Element::Rect && m_filled;
    e.seed = newSeed();
    return e;
}

Element BoardCanvas::strokeFrom(const QList<QPointF> &points, bool final) const
{
    Element e = m_shape;
    e.pos = points.first();
    // Average neighbours to remove hand jitter. Shown while drawing too, so that
    // nothing jumps when the pen is lifted.
    Path smooth(points.cbegin(), points.cend());
    for (qsizetype i = 1; i + 1 < points.size(); ++i)
        smooth[size_t(i)] = (points[i - 1] + 2 * points[i] + points[i + 1]) / 4;
    if (final)
        smooth = simplified(smooth, 0.35 / m_zoom);
    e.points.reserve(qsizetype(smooth.size()));
    for (const QPointF p : smooth)
        e.points.append(p - e.pos);
    return e;
}

void BoardCanvas::setFloating(const QList<Element> &elements, bool hideOriginals)
{
    m_floating = elements;
    m_floatChanged = true;
    QSet<QString> hidden;
    if (hideOriginals)
        for (const Element &e : elements)
            hidden.insert(e.id);
    if (m_editingText && !m_textIsNew)
        hidden.insert(m_textElement.id);
    if (hidden != m_hidden) {
        m_hidden = hidden;
        m_orderChanged = true;
    }
    update();
}

void BoardCanvas::mousePressEvent(QMouseEvent *event)
{
    event->accept();
    m_modifiers = event->modifiers();
    m_lastItem = event->position();
    if (m_gesture != NoGesture)
        return; // a second button during a drag
    if (endText())
        return; // this click only put the text down
    forceActiveFocus(Qt::MouseFocusReason);
    m_pressItem = event->position();
    const QPointF at = toBoard(m_pressItem);

    if (event->button() == Qt::MiddleButton || m_space) {
        m_gesture = Panning;
        updateCursor();
        return;
    }
    switch (activeTool()) {
    case Pen:
        m_gesture = Drawing;
        m_shape = newElement(Element::Stroke, at);
        m_stroke = {at};
        setFloating({strokeFrom(m_stroke, false)}, false);
        break;
    case Rectangle:
    case Arrow:
        m_gesture = Shaping;
        m_shape = newElement(m_tool == Arrow ? Element::Arrow : Element::Rect, at);
        break;
    case Eraser:
        m_gesture = Erasing;
        eraseAlong(at, at);
        break;
    case Text:
        if (const Element *hit = hitTest(at); hit && hit->type == Element::Text)
            beginText(*hit, false);
        else
            beginText(newElement(Element::Text, at), true);
        break;
    case Select: {
        if (const Handle handle = handleAt(m_pressItem); handle != NoHandle) {
            m_handle = handle;
            m_boxBefore = m_boxNow = selectionBounds();
            m_originals.clear();
            for (const Element &e : m_document->elements())
                if (m_selection.contains(e.id))
                    m_originals.append(e);
            m_gesture = Resizing;
            setFloating(m_originals, true);
            break;
        }
        const Element *hit = hitTest(at);
        m_pressedId = hit ? hit->id : QString();
        const bool shift = m_modifiers & Qt::ShiftModifier;
        if (hit && shift) {
            QSet<QString> ids = m_selection;
            if (!ids.remove(hit->id))
                ids.insert(hit->id);
            select(ids);
            if (ids.contains(m_pressedId))
                m_gesture = Pressed;
        } else if (hit) {
            if (!m_selection.contains(hit->id))
                select({hit->id});
            m_gesture = Pressed;
        } else if (!shift && !m_selection.isEmpty() && holds(selectionBounds(), at)) {
            m_gesture = Pressed; // dragging works from anywhere inside the box
        } else {
            m_selectionBefore = shift ? m_selection : QSet<QString>();
            select(m_selectionBefore);
            m_band = QRectF(at, at);
            m_gesture = Banding;
        }
        break;
    }
    }
    updateCursor();
}

void BoardCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Qt sends this right after the second press, which began a click or a rubber band.
    if (event->button() == Qt::LeftButton && m_editable && m_document && activeTool() == Select
        && (m_gesture == NoGesture || m_gesture == Pressed || m_gesture == Banding) && !m_space && !m_editingText && handleAt(event->position()) == NoHandle) {
        const QPointF at = toBoard(event->position());
        const Element *hit = hitTest(at);
        if (hit && hit->type == Element::Text) {
            event->accept();
            m_gesture = NoGesture;
            beginText(*hit, false);
            return;
        }
        if (!hit || hit->type == Element::Rect) { // inside a filled box counts as empty
            event->accept();
            m_gesture = NoGesture;
            beginText(newElement(Element::Text, at), true);
            return;
        }
    }
    mousePressEvent(event);
}

void BoardCanvas::mouseMoveEvent(QMouseEvent *event)
{
    event->accept();
    const QPointF previous = std::exchange(m_lastItem, event->position());
    m_modifiers = event->modifiers();
    if (m_gesture == Panning) {
        applyView(m_offset + m_lastItem - previous, m_zoom);
    } else if (m_gesture == Drawing) {
        const QPointF at = toBoard(m_lastItem);
        if (at != m_stroke.last()) {
            m_stroke.append(at);
            setFloating({strokeFrom(m_stroke, false)}, false);
        }
    } else if (m_gesture == Erasing) {
        eraseAlong(toBoard(previous), toBoard(m_lastItem));
    } else {
        continueGesture();
    }
}

// Brings shapes, moves, resizes and the rubber band up to date with the pointer.
void BoardCanvas::continueGesture()
{
    // A shape ends at the edge of the board, not somewhere behind what is next to it.
    const bool toEdge = m_gesture == Shaping || m_gesture == Resizing;
    const QPointF at = toBoard(!toEdge ? m_lastItem : QPointF(std::clamp(m_lastItem.x(), 0.0, std::max(0.0, width())),
                                                             std::clamp(m_lastItem.y(), 0.0, std::max(0.0, height()))));
    const QPointF travelled = m_lastItem - m_pressItem;
    const bool shift = m_modifiers & Qt::ShiftModifier;

    if (m_gesture == Pressed && m_editable && std::hypot(travelled.x(), travelled.y()) >= kDragStart)
        startMoving();

    switch (m_gesture) {
    case Shaping: {
        const QPointF from = toBoard(m_pressItem);
        const QPointF to = shift ? snappedEnd(from, at, m_shape.type) : at;
        if (m_shape.type == Element::Rect) {
            const QRectF r = QRectF(from, to).normalized();
            m_shape.pos = r.topLeft();
            m_shape.size = r.size();
        } else {
            m_shape.size = {to.x() - from.x(), to.y() - from.y()};
        }
        setFloating({m_shape}, false);
        break;
    }
    case Moving: {
        QPointF by = at - toBoard(m_pressItem);
        if (shift) // along one axis
            (std::abs(by.x()) > std::abs(by.y()) ? by.ry() : by.rx()) = 0;
        m_floatOffset = keptInView(m_boxBefore, by);
        update();
        break;
    }
    case Resizing:
        resizeTo(at);
        break;
    case Banding: {
        m_band = QRectF(toBoard(m_pressItem), at).normalized();
        QSet<QString> ids = m_selectionBefore;
        if (m_document)
            for (const Element &e : m_document->elements())
                if (encloses(m_band, e.bounds()))
                    ids.insert(e.id);
        select(ids);
        update();
        break;
    }
    default:
        break;
    }
}

QPointF BoardCanvas::keptInView(const QRectF &box, QPointF by) const
{
    const QPointF gap(kBoxGap / m_zoom, kBoxGap / m_zoom); // room for the frame around it
    const QPointF first = toBoard({0, 0}) + gap - box.topLeft();
    const QPointF last = toBoard({width(), height()}) - gap - box.bottomRight();
    // What is partly outside already, or larger than the view, may stay so, but goes no further.
    const auto kept = [](double move, double a, double b) { return std::clamp(move, std::min({0.0, a, b}), std::max({0.0, a, b})); };
    return {kept(by.x(), first.x(), last.x()), kept(by.y(), first.y(), last.y())};
}

void BoardCanvas::startMoving()
{
    if (!m_document)
        return;
    m_boxBefore = selectionBounds();
    m_duplicating = m_modifiers & Qt::AltModifier;
    m_originals.clear();
    for (const Element &e : m_document->elements()) {
        if (!m_selection.contains(e.id))
            continue;
        m_originals.append(e);
        if (m_duplicating)
            m_originals.last().id = newElementId();
    }
    m_gesture = Moving;
    m_floatOffset = {};
    setFloating(m_originals, !m_duplicating);
    updateCursor();
}

void BoardCanvas::resizeTo(QPointF at)
{
    const bool shift = m_modifiers & Qt::ShiftModifier;
    if (m_handle == Tail || m_handle == Tip) {
        Element e = m_originals.first();
        const QPointF tail = e.pos, tip = e.pos + asPoint(e.size);
        const QPointF fixed = m_handle == Tip ? tail : tip;
        const QPointF moved = shift ? snappedEnd(fixed, at, Element::Arrow) : at;
        const QPointF newTail = m_handle == Tip ? tail : moved, newTip = m_handle == Tip ? moved : tip;
        e.pos = newTail;
        e.size = {newTip.x() - newTail.x(), newTip.y() - newTail.y()};
        m_boxNow = e.bounds();
        setFloating({e}, true);
        return;
    }
    // The pointer's travel moves the edges, so the box does not jump by its gap.
    const QPointF by = at - toBoard(m_pressItem);
    const QRectF &was = m_boxBefore;
    const bool west = m_handle == TopLeft || m_handle == Left || m_handle == BottomLeft;
    const bool east = m_handle == TopRight || m_handle == Right || m_handle == BottomRight;
    const bool north = m_handle == TopLeft || m_handle == Top || m_handle == TopRight;
    const bool south = m_handle == BottomLeft || m_handle == Bottom || m_handle == BottomRight;
    const double least = std::max(4 / m_zoom, 1.0);
    double w = was.width(), h = was.height();
    if (east || west)
        w = std::max(std::min(least, w), w + (east ? by.x() : -by.x()));
    if (north || south)
        h = std::max(std::min(least, h), h + (south ? by.y() : -by.y()));
    const bool onlyText = m_originals.size() == 1 && m_originals.first().type == Element::Text;
    if ((shift || growsEvenly(m_originals)) && was.width() > 0 && was.height() > 0) {
        const double sx = w / was.width(), sy = h / was.height();
        double s = !(east || west) ? sy : !(north || south) ? sx : std::max(sx, sy);
        for (const Element &e : std::as_const(m_originals))
            if (e.type == Element::Picture)
                s = std::max(s, smallest(e.size, m_zoom));
        w = was.width() * s;
        h = was.height() * s;
    }
    const double x = west ? was.right() - w : east ? was.left() : was.center().x() - w / 2;
    const double y = north ? was.bottom() - h : south ? was.top() : was.center().y() - h / 2;
    m_boxNow = QRectF(x, y, w, h);
    QList<Element> now;
    now.reserve(m_originals.size());
    for (const Element &e : std::as_const(m_originals))
        now.append(e.mapped(was, m_boxNow));
    if (onlyText)
        now.first().size = measured(now.first().text, now.first().fontSize, m_fontFamily);
    setFloating(now, true);
}

void BoardCanvas::eraseAlong(QPointF a, QPointF b)
{
    if (!m_document)
        return;
    bool any = false;
    for (const Element &e : m_document->elements()) {
        if (m_fading.contains(e.id) || !e.hitBySegment(a, b, kReach / m_zoom))
            continue;
        m_fading.insert(e.id);
        m_touched.insert(e.id);
        any = true;
    }
    if (any) {
        m_orderChanged = true;
        update();
    }
}

void BoardCanvas::mouseReleaseEvent(QMouseEvent *event)
{
    event->accept();
    const Qt::MouseButton started = m_gesture == Panning && !m_space && !(event->buttons() & Qt::MiddleButton)
        ? event->button() : m_gesture == Panning ? event->button() : Qt::LeftButton;
    if (event->button() != started)
        return;
    m_modifiers = event->modifiers();
    // The last stretch may not have been reported as a move.
    if (event->position() != m_lastItem)
        mouseMoveEvent(event);
    endGesture();
}

void BoardCanvas::mouseUngrabEvent()
{
    endGesture();
}

void BoardCanvas::endGesture()
{
    const Gesture gesture = std::exchange(m_gesture, NoGesture);
    if (gesture == NoGesture)
        return;
    const QList<Element> floating = m_floating;
    const QPointF by = std::exchange(m_floatOffset, {});
    const QSet<QString> fading = std::exchange(m_fading, {});
    const QPointF travelled = m_lastItem - m_pressItem;
    const bool dragged = std::hypot(travelled.x(), travelled.y()) >= kDragStart;
    setFloating({}, false);

    const bool mayEdit = m_editable && m_document;
    switch (gesture) {
    case Drawing:
        if (mayEdit)
            m_document->add({strokeFrom(m_stroke, true)});
        m_stroke.clear();
        break;
    case Shaping:
        if (mayEdit && dragged && !floating.isEmpty())
            addAndSelect({m_shape});
        break;
    case Erasing:
        m_touched += fading;
        m_orderChanged = true;
        if (mayEdit && !fading.isEmpty())
            m_document->remove(fading);
        break;
    case Pressed:
        // A plain click on one of several selected things picks just that one.
        if (!(m_modifiers & Qt::ShiftModifier))
            select(m_pressedId.isEmpty() ? QSet<QString>() : QSet<QString>{m_pressedId});
        break;
    case Moving:
        if (mayEdit && !by.isNull()) {
            QList<Element> moved = m_originals;
            for (Element &e : moved)
                e.pos += by;
            if (m_duplicating)
                addAndSelect(moved);
            else
                m_document->update(moved);
        }
        break;
    case Resizing:
        if (mayEdit && m_lastItem != m_pressItem && floating != m_originals)
            m_document->update(floating);
        break;
    default:
        break;
    }
    m_originals.clear();
    m_handle = NoHandle;
    updateCursor();
    update();
}

void BoardCanvas::cancelGesture()
{
    const Gesture gesture = std::exchange(m_gesture, NoGesture);
    if (gesture == NoGesture)
        return;
    m_touched += m_fading;
    m_fading.clear();
    m_stroke.clear();
    m_originals.clear();
    m_floatOffset = {};
    m_handle = NoHandle;
    m_orderChanged = true;
    setFloating({}, false);
    if (gesture == Banding)
        select(m_selectionBefore);
    updateCursor();
}

void BoardCanvas::finish()
{
    endGesture();
    endText();
}

// ---- text

void BoardCanvas::beginText(const Element &element, bool isNew)
{
    if (!m_document || !m_editable)
        return;
    m_textElement = element;
    m_textIsNew = isNew;
    if (isNew) {
        // Centre the first line on the pointer.
        const double line = measured(QStringLiteral("x"), element.fontSize, m_fontFamily).height();
        m_textElement.pos.ry() -= line / 2;
        select({});
    } else {
        select({element.id});
    }
    m_editingText = true;
    setFloating({}, false);
    updateCursor();
    // The handler may answer at once, so everything is in place by now.
    const Element e = m_textElement;
    emit textEditRequested(isNew ? QString() : e.id, e.pos, e.text, e.fontSize, lineColor(e));
}

bool BoardCanvas::endText()
{
    if (!m_editingText)
        return false;
    emit finishTextRequested();
    if (m_editingText) { // nobody answered: leave the text as it was
        m_editingText = false;
        setFloating({}, false);
    }
    return true;
}

void BoardCanvas::draftText(const QString &text)
{
    if (!m_editingText || !m_document || !m_editable)
        return;
    QString clean = text;
    clean.replace(QChar::LineSeparator, u'\n').replace(QChar::ParagraphSeparator, u'\n');
    if (clean.trimmed().isEmpty()) {
        m_document->setDraft(std::nullopt);
        return;
    }
    if (m_textElement.id.isEmpty())
        m_textElement.id = newElementId();
    Element e = m_textElement;
    e.text = clean;
    e.size = measured(clean, e.fontSize, m_fontFamily);
    m_document->setDraft(e);
}

void BoardCanvas::commitText(const QString &id, QPointF boardPos, const QString &text, QSizeF size)
{
    Q_UNUSED(size) // measured here instead, so that pasted and typed text agree
    if (!m_editingText || id != (m_textIsNew ? QString() : m_textElement.id))
        return; // an answer to a question that is no longer open
    m_editingText = false;
    if (m_document)
        m_document->setDraft(std::nullopt); // becomes a real element, or nothing, below
    setFloating({}, false);

    QString clean = text;
    clean.replace(QChar::LineSeparator, u'\n').replace(QChar::ParagraphSeparator, u'\n');
    Element e = m_textElement;
    e.text = clean;
    e.pos = boardPos;
    const Element *existing = m_document && !m_textIsNew ? m_document->find(e.id) : nullptr;
    const bool blank = clean.trimmed().isEmpty();
    if (!m_document || !m_editable) {
        // nothing to write to
    } else if (blank) {
        if (existing)
            m_document->remove({e.id});
        setTool(Select);
    } else if (existing) {
        if (existing->text != clean) {
            Element next = *existing;
            next.text = clean;
            next.size = measured(clean, next.fontSize, m_fontFamily);
            m_document->update({next});
        }
        setTool(Select);
        select({e.id});
    } else {
        // New, or the original vanished meanwhile; what was typed is kept either way.
        e.id = newElementId();
        e.size = measured(clean, e.fontSize, m_fontFamily);
        addAndSelect({e});
    }
    updateCursor();
    update();
}

// ---- commands

void BoardCanvas::selectAll()
{
    finish();
    if (!m_document)
        return;
    setTool(Select);
    QSet<QString> ids;
    for (const Element &e : m_document->elements())
        ids.insert(e.id);
    select(ids);
}

void BoardCanvas::deleteSelection()
{
    finish();
    if (m_document && m_editable && !m_selection.isEmpty())
        m_document->remove(QSet<QString>(m_selection));
}

void BoardCanvas::duplicateSelection()
{
    finish();
    if (!m_document || !m_editable || m_selection.isEmpty())
        return;
    QList<Element> copies;
    for (const Element &e : m_document->elements()) {
        if (!m_selection.contains(e.id))
            continue;
        copies.append(e);
        copies.last().id = newElementId();
        copies.last().pos += QPointF(16, 16) / m_zoom;
    }
    addAndSelect(copies);
}

void BoardCanvas::copySelection() const
{
    if (!m_document || m_selection.isEmpty())
        return;
    QJsonArray array;
    QStringList words;
    for (const Element &e : m_document->elements()) {
        if (!m_selection.contains(e.id))
            continue;
        array.append(e.toJson());
        if (e.type == Element::Text)
            words.append(e.text);
    }
    const Element *one = singleSelected();
    QMimeData *data = one && one->type == Element::Picture ? copiedPicture(*one) : new QMimeData;
    data->setData(kMimeType, QJsonDocument(array).toJson(QJsonDocument::Compact));
    if (!words.isEmpty())
        data->setText(words.join(u'\n'));
    QGuiApplication::clipboard()->setMimeData(data);
}

void BoardCanvas::paste()
{
    finish();
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!m_document || !m_editable || !data)
        return;
    const QPointF spot = pasteSpot();
    QList<Element> elements;
    if (data->hasFormat(kMimeType)) {
        const QJsonArray array = QJsonDocument::fromJson(data->data(kMimeType)).array();
        for (const auto &value : array) {
            if (auto e = Element::fromJson(value.toObject())) {
                e->id = newElementId();
                elements.append(*e);
            }
        }
    } else if (addFrom(data, spot)) {
        return;
    } else if (data->hasText()) {
        QString text = data->text();
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n').replace(u'\t', QStringLiteral("    "));
        while (text.endsWith(u'\n'))
            text.chop(1);
        if (!text.trimmed().isEmpty()) {
            Element e = newElement(Element::Text, {});
            e.text = text;
            e.size = measured(text, e.fontSize, m_fontFamily);
            elements.append(e);
        }
    }
    if (elements.isEmpty())
        return;
    const QPointF by = spot - boundsOf(elements).center();
    for (Element &e : elements)
        e.pos += by;
    addAndSelect(elements);
}

void BoardCanvas::addWords(const QString &words, QPointF centre)
{
    QString text = words;
    text.replace(QChar::ParagraphSeparator, u'\n').replace(QChar::LineSeparator, u'\n').replace(u'\t', QStringLiteral("    "));
    while (text.endsWith(u'\n'))
        text.chop(1);
    while (text.startsWith(u'\n'))
        text.remove(0, 1);
    if (text.trimmed().isEmpty())
        return;
    Element e = newElement(Element::Text, {});
    const double most = std::max(e.fontSize * 6, std::min(e.fontSize * 18, width() / m_zoom * 0.7));
    e.text = wrapped(text, most, e.fontSize, m_fontFamily);
    e.size = measured(e.text, e.fontSize, m_fontFamily);
    e.pos = centre - asPoint(e.size) / 2;
    // Pushed inside if it was let go near an edge; the beginning matters most.
    const QPointF gap(kBoxGap / m_zoom, kBoxGap / m_zoom);
    const QPointF first = toBoard({0, 0}) + gap, last = toBoard({width(), height()}) - gap - asPoint(e.size);
    e.pos = {std::max(first.x(), std::min(e.pos.x(), last.x())), std::max(first.y(), std::min(e.pos.y(), last.y()))};
    addAndSelect({e});
}

QPointF BoardCanvas::pasteSpot()
{
    const QPointF spot = toBoard(m_hovering ? m_lastItem : QPointF(width() / 2, height() / 2));
    m_pastes = spot == m_pastedAt ? m_pastes + 1 : 0;
    m_pastedAt = spot;
    return spot + QPointF(16, 16) * m_pastes / m_zoom;
}

// ---- keys

// True if the canvas uses this key. `onlyAsk` answers without doing anything.
bool BoardCanvas::handleKey(QKeyEvent *event, bool onlyAsk)
{
    const int key = event->key();
    const auto mods = event->modifiers() & ~Qt::KeypadModifier;
    const bool idle = m_gesture == NoGesture;
    const auto run = [&](auto &&action) {
        if (!onlyAsk)
            action();
        return true;
    };

    if (mods == Qt::ControlModifier || mods == (Qt::ControlModifier | Qt::ShiftModifier)) {
        const bool shift = mods & Qt::ShiftModifier;
        switch (key) {
        case Qt::Key_Z:
        case Qt::Key_Y:
            if (key == Qt::Key_Y && shift)
                return false;
            return run([&] {
                if (!idle) {
                    cancelGesture(); // the drag itself is what gets undone
                } else if (m_document && m_editable) {
                    if (key == Qt::Key_Y || shift)
                        m_document->redo();
                    else
                        m_document->undo();
                }
            });
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            return run([&] { zoomBy(1.25); });
        case Qt::Key_Minus:
        case Qt::Key_Underscore:
            return run([&] { zoomBy(0.8); });
        default:
            break;
        }
        if (shift)
            return false;
        switch (key) {
        case Qt::Key_A: return run([&] { selectAll(); });
        case Qt::Key_D: return run([&] { duplicateSelection(); });
        case Qt::Key_C: return run([&] { copySelection(); });
        case Qt::Key_X:
            return run([&] {
                if (m_editable) {
                    finish();
                    copySelection();
                    deleteSelection();
                }
            });
        case Qt::Key_V: return run([&] { paste(); });
        case Qt::Key_0: return run([&] { resetView(); });
        default: return false;
        }
    }

    const bool shiftOnly = mods == Qt::ShiftModifier;
    if (mods != Qt::NoModifier && !shiftOnly)
        return false;
    switch (key) {
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down: {
        if (m_selection.isEmpty() || !m_editable || !m_document)
            return false;
        const double step = shiftOnly ? 20 : 2;
        const QPointF by(key == Qt::Key_Left ? -step : key == Qt::Key_Right ? step : 0,
                         key == Qt::Key_Up ? -step : key == Qt::Key_Down ? step : 0);
        return run([&] {
            finish();
            QList<Element> moved;
            for (const Element &e : m_document->elements()) {
                if (m_selection.contains(e.id)) {
                    moved.append(e);
                    moved.last().pos += by;
                }
            }
            m_document->update(moved);
        });
    }
    default:
        break;
    }
    if (shiftOnly)
        return false;
    const auto pick = [&](Tool tool) { return run([&] { if (m_editable) setTool(tool); }); };
    switch (key) {
    case Qt::Key_1: case Qt::Key_V: return pick(Select);
    case Qt::Key_2: case Qt::Key_P: return pick(Pen);
    case Qt::Key_3: case Qt::Key_R: return pick(Rectangle);
    case Qt::Key_4: case Qt::Key_A: return pick(Arrow);
    case Qt::Key_5: case Qt::Key_T: return pick(Text);
    case Qt::Key_6: case Qt::Key_E: return pick(Eraser);
    case Qt::Key_7: case Qt::Key_I:
        return run([&] { if (m_editable) emit pictureWanted(); });
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        return run([&] { deleteSelection(); });
    case Qt::Key_Space:
        return run([&] {
            if (!event->isAutoRepeat()) {
                m_space = true;
                updateCursor();
            }
        });
    case Qt::Key_Escape:
        if (idle && m_selection.isEmpty() && activeTool() == Select)
            return false;
        return run([&] {
            if (!idle)
                cancelGesture();
            else if (!m_selection.isEmpty())
                select({});
            else
                setTool(Select);
        });
    default:
        return false;
    }
}

bool BoardCanvas::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        // Claims our keys before a window shortcut can take them.
        event->setAccepted(handleKey(static_cast<QKeyEvent *>(event), true));
        return event->isAccepted();
    }
    if (event->type() == QEvent::NativeGesture) {
        auto *gesture = static_cast<QNativeGestureEvent *>(event);
        if (gesture->gestureType() == Qt::ZoomNativeGesture) {
            zoomAt(gesture->position(), 1 + gesture->value());
            return true;
        }
    }
    return QQuickItem::event(event);
}

void BoardCanvas::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Shift && m_gesture != NoGesture) {
        m_modifiers |= Qt::ShiftModifier;
        continueGesture();
    }
    event->setAccepted(handleKey(event, false));
}

void BoardCanvas::keyReleaseEvent(QKeyEvent *event)
{
    event->ignore();
    if (event->key() == Qt::Key_Shift && m_gesture != NoGesture) {
        m_modifiers &= ~Qt::ShiftModifier;
        continueGesture();
    } else if (event->key() == Qt::Key_Space && !event->isAutoRepeat() && m_space) {
        m_space = false;
        updateCursor();
        event->accept();
    }
}

void BoardCanvas::focusOutEvent(QFocusEvent *event)
{
    m_space = false; // its release will go elsewhere
    endGesture();
    updateCursor();
    QQuickItem::focusOutEvent(event);
}

// ---- pointer extras

void BoardCanvas::wheelEvent(QWheelEvent *event)
{
    event->accept();
    // Touchpad scrolling arrives with scroll phases on Wayland; wheels do not.
    const bool touchpad = event->phase() != Qt::NoScrollPhase;
    if (touchpad && !(event->modifiers() & Qt::ControlModifier)) {
        const QPointF by = event->pixelDelta().isNull() ? QPointF(event->angleDelta()) / 4 : QPointF(event->pixelDelta());
        applyView(m_offset + by, m_zoom);
    } else {
        zoomAt(event->position(), std::pow(1.0015, event->angleDelta().y()));
    }
    if (m_gesture != Panning)
        continueGesture(); // the board moved under a drag in progress
}

void BoardCanvas::hoverMoveEvent(QHoverEvent *event)
{
    m_hovering = true;
    if (m_gesture == NoGesture) {
        m_lastItem = event->position();
        updateCursor();
    }
    event->ignore();
}

void BoardCanvas::hoverLeaveEvent(QHoverEvent *event)
{
    m_hovering = false;
    event->ignore();
}

void BoardCanvas::updateCursor()
{
    QCursor cursor = Qt::ArrowCursor;
    if (m_gesture == Panning)
        cursor = Qt::ClosedHandCursor;
    else if (m_space)
        cursor = Qt::OpenHandCursor;
    else if (activeTool() == Eraser)
        cursor = eraserCursor();
    else if (activeTool() == Text)
        cursor = Qt::IBeamCursor;
    else if (activeTool() != Select)
        cursor = Qt::CrossCursor;
    else if (m_gesture == Moving)
        cursor = Qt::SizeAllCursor;
    else if (m_gesture == Resizing || (m_gesture == NoGesture && m_hovering)) {
        switch (m_gesture == Resizing ? m_handle : handleAt(m_lastItem)) {
        case TopLeft: case BottomRight: cursor = Qt::SizeFDiagCursor; break;
        case TopRight: case BottomLeft: cursor = Qt::SizeBDiagCursor; break;
        case Top: case Bottom: cursor = Qt::SizeVerCursor; break;
        case Left: case Right: cursor = Qt::SizeHorCursor; break;
        case Tail: case Tip: cursor = Qt::PointingHandCursor; break;
        case NoHandle:
            if (hitTest(toBoard(m_lastItem)))
                cursor = Qt::SizeAllCursor;
        }
    }
    if (cursor.shape() != this->cursor().shape())
        setCursor(cursor);
}

// ---- drawing

QSGNode *BoardCanvas::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = static_cast<CanvasNode *>(old);
    if (!root) {
        root = new CanvasNode;
        m_reset = m_floatChanged = true;
        if (m_pictures)
            m_pictures->forget(); // the textures went with the old node
    }
    if (std::exchange(m_reset, false)) {
        root->dropAll();
        m_orderChanged = true;
    }
    static const QList<Element> none;
    const QList<Element> &elements = m_document ? m_document->elements() : none;
    const double dpr = window()->effectiveDevicePixelRatio();
    const double detail = m_detail * dpr;
    const auto look = [&](const Element &e) {
        Look out{lineColor(e), fillColor(e), m_fontFamily, detail};
        if (e.type == Element::Picture) {
            const Shown shown = root->pictures.value(e.picture);
            out.texture = shown.texture.get();
            out.seeThrough = shown.seeThrough;
            if (m_pictures)
                out.problem = m_pictures->problem(e.picture);
        }
        return out;
    };
    QElapsedTimer timer;
    timer.start();
    const auto ms = [&] { return double(timer.nsecsElapsed()) / 1e6; };

    QMatrix4x4 matrix;
    matrix.translate(float(m_offset.x()), float(m_offset.y()));
    matrix.scale(float(m_zoom));
    if (matrix != root->view.matrix())
        root->view.setMatrix(matrix);

    if (std::exchange(m_recolored, false)) {
        for (Entry &entry : root->entries)
            entry.stale = true;
        m_orderChanged = m_floatChanged = true;
    }

    // Pictures that were read since the last frame. The textures they replace must live until
    // the nodes that show them have been built again below.
    std::vector<std::shared_ptr<QSGTexture>> replaced;
    if (!m_pictures) {
        for (const Shown &shown : std::as_const(root->pictures))
            replaced.push_back(shown.texture);
        root->pictures.clear();
    } else if (m_pictures->hasReady()) {
        QSet<QString> changed;
        qint64 most = std::numeric_limits<qint64>::max();
        while (auto ready = m_pictures->take(most)) {
            changed.insert(ready->name);
            if (ready->image.isNull())
                continue; // it turned out to have a problem
            Shown &shown = root->pictures[ready->name];
            replaced.push_back(shown.texture);
            shown = {std::shared_ptr<QSGTexture>(window()->createTextureFromImage(ready->image, QQuickWindow::TextureHasMipmaps)),
                     ready->seeThrough};
            most = std::min(most, kUploadBudget) - ready->image.sizeInBytes();
        }
        for (const Element &e : std::as_const(root->near))
            if (changed.contains(e.picture))
                m_touched.insert(e.id);
        m_orderChanged = m_floatChanged = true;
    }

    // Cull to an area larger than the view, so small pans change nothing.
    const QRectF view(toBoard({0, 0}), toBoard({width(), height()}));
    const bool moved = !root->culled.contains(view) || root->culled.width() > view.width() * 4;
    bool unfinished = false;
    if (m_orderChanged || moved || root->unfinished) {
        if (moved)
            root->culled = view.adjusted(-view.width() / 2, -view.height() / 2, view.width() / 2, view.height() / 2);
        for (const QString &id : std::as_const(m_touched))
            if (const auto it = root->entries.find(id); it != root->entries.end())
                it->stale = true;
        ++root->stamp;
        root->near.clear();
        QSGNode *next = nullptr;
        for (auto it = elements.crbegin(); it != elements.crend(); ++it) {
            const Element &e = *it;
            Entry &entry = root->entries[e.id];
            entry.stamp = root->stamp;
            const bool isNew = !entry.node && entry.stale;
            if (entry.stale) {
                const double pad = e.type == Element::Text ? e.fontSize / 4 : e.strokeWidth() + 8;
                entry.bounds = e.bounds().adjusted(-pad, -pad, pad, pad);
            }
            const bool near = touch(root->culled, entry.bounds);
            if (near && e.type == Element::Picture)
                root->near.append(e);
            if (m_hidden.contains(e.id) || !near) {
                if (entry.node && e.type == Element::Picture) {
                    root->drop(entry); // or it would point at a texture that may go
                    entry.stale = true;
                } else if (entry.node && entry.node->parent()) {
                    root->scene.removeChildNode(entry.node);
                }
                continue;
            }
            if (!entry.node || entry.stale) {
                // What just changed must not flicker; the rest of a new board can wait a frame.
                if (!entry.node && ms() > kBuildBudgetMs && !(isNew && m_touched.contains(e.id))) {
                    unfinished = true;
                    continue;
                }
                if (!entry.node)
                    entry.node = new ElementNode;
                entry.node->build(window(), e, look(e), true);
                entry.stale = false;
            }
            if (!entry.node->parent()) {
                if (next)
                    root->scene.insertChildNodeBefore(entry.node, next);
                else
                    root->scene.appendChildNode(entry.node);
            }
            next = entry.node;
        }
        if (root->entries.size() != elements.size()) {
            for (auto it = root->entries.begin(); it != root->entries.end();) {
                if (it->stamp == root->stamp) {
                    ++it;
                } else {
                    root->drop(*it);
                    it = root->entries.erase(it);
                }
            }
        }
        m_orderChanged = false;
        m_touched.clear();
    }
    root->unfinished = unfinished;

    // Bring stale detail up to date a few milliseconds per frame.
    const double begun = ms();
    for (const Element &e : elements) {
        const auto it = root->entries.constFind(e.id);
        if (it == root->entries.cend() || !it->node || !it->node->parent() || !it->node->outOfDate(e, detail))
            continue;
        if (unfinished || ms() - begun > kDetailBudgetMs) {
            unfinished = true;
            break;
        }
        it->node->build(window(), e, look(e), true);
    }

    if (std::exchange(m_floatChanged, false)) {
        clear(&root->floating);
        for (const Element &e : std::as_const(m_floating)) {
            auto *node = new ElementNode;
            Look now = look(e);
            now.detail = m_zoom * dpr;
            node->build(window(), e, now, false);
            root->floating.appendChildNode(node);
        }
    }
    QMatrix4x4 shift;
    shift.translate(float(m_floatOffset.x()), float(m_floatOffset.y()));
    if (shift != root->floating.matrix())
        root->floating.setMatrix(shift);

    if (m_pictures) {
        QList<PictureCache::Want> wants, later;
        for (const Element &e : std::as_const(m_floating))
            if (e.type == Element::Picture)
                wants.append({e.picture, e.size * m_zoom * dpr});
        for (const Element &e : std::as_const(root->near))
            (touch(view, e.bounds()) ? wants : later).append({e.picture, e.size * detail});
        m_pictures->want(wants + later);
        root->pictures.removeIf([&](auto it) { return !m_pictures->holds(it.key()); }); // no node shows these
    } else if (!root->near.isEmpty()) {
        QMetaObject::invokeMethod(this, [this] { // it belongs to the interface thread
            if (!m_pictures) {
                m_pictures = std::make_unique<PictureCache>(m_pictureFolder);
                connect(m_pictures.get(), &PictureCache::changed, this, &QQuickItem::update);
            }
            update();
        }, Qt::QueuedConnection);
    }

    // Selection, handles and rubber band, always one pixel thin.
    OverlayMesh overlay{{}, 1 / dpr};
    const auto toItemRect = [&](const QRectF &r) { return QRectF(toItem(r.topLeft()), toItem(r.bottomRight())); };
    if (!m_selection.isEmpty() && !m_editingText) {
        const Element *one = m_gesture == Resizing && m_floating.size() == 1 ? &m_floating.first() : singleSelected();
        if (m_selection.size() > 1 && m_gesture != Moving && m_gesture != Resizing) {
            for (const Element &e : elements) {
                const QRectF box = m_selection.contains(e.id) ? toItemRect(e.bounds()) : QRectF();
                if (m_selection.contains(e.id) && touch(box, boundingRect()))
                    overlay.frame(box.adjusted(-4, -4, 4, 4), m_accent, 0.35);
            }
        }
        if (!one || one->type != Element::Arrow || m_gesture == Moving) {
            overlay.frame(toItemRect(selectionBounds()).adjusted(-kBoxGap, -kBoxGap, kBoxGap, kBoxGap), m_accent,
                          m_gesture == Moving ? 0.5 : 0.9);
        }
        for (const auto &[handle, at] : handles())
            overlay.disc(at, 4.5, m_accent);
    }
    if (m_gesture == Banding) {
        overlay.fill(toItemRect(m_band), m_accent, 0.08);
        overlay.frame(toItemRect(m_band), m_accent, 0.7);
    }
    if (!overlay.mesh.indices.empty() || (root->overlay.geometry() && root->overlay.geometry()->indexCount() > 0)
        || !root->overlay.geometry())
        root->overlay.setMesh(overlay.mesh);

    if (unfinished || (m_pictures && m_pictures->hasReady()))
        QMetaObject::invokeMethod(this, [this] { update(); }, Qt::QueuedConnection);
    return root;
}

}
