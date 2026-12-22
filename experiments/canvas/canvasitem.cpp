#include "canvasitem.h"

#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <cmath>
#include <cstring>

namespace {
constexpr double kRebuildBudgetMs = 4;

class ElementNode : public QSGGeometryNode
{
public:
    ElementNode()
    {
        setFlags(OwnsGeometry | OwnsMaterial | OwnedByParent);
        setMaterial(new QSGVertexColorMaterial);
    }
    void build(const Element &e, double scale)
    {
        const Mesh mesh = tessellate(e, scale);
        auto *g = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(),
                                  int(mesh.vertices.size()), int(mesh.indices.size()));
        g->setDrawingMode(QSGGeometry::DrawTriangles);
        if (!mesh.vertices.empty()) {
            std::memcpy(g->vertexData(), mesh.vertices.data(), mesh.vertices.size() * sizeof(mesh.vertices[0]));
            std::memcpy(g->indexData(), mesh.indices.data(), mesh.indices.size() * sizeof(quint16));
        }
        setGeometry(g);
        markDirty(DirtyGeometry);
        detail = scale;
    }
    double detail = 0;
};

class CanvasNode : public QSGTransformNode
{
public:
    ~CanvasNode() override
    {
        for (ElementNode *n : nodes)
            if (n && !n->parent())
                delete n; // culled nodes are ours; attached ones go with the tree
    }
    std::vector<ElementNode *> nodes;
    ElementNode *live = nullptr;
    QRectF culled;
    int generation = -1;
    size_t known = 0;
    int visible = 0;
};
}

CanvasItem::CanvasItem(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton);
    m_settle.setSingleShot(true);
    m_settle.setInterval(150);
    connect(&m_settle, &QTimer::timeout, this, [this] { m_detail = m_zoom; update(); });
}

void CanvasItem::load(int count)
{
    m_elements = generateElements(count, &m_world);
    ++m_generation;
    emit changed();
    update();
}

double CanvasItem::fitZoom() const
{
    return std::min(width() / m_world.width(), height() / m_world.height()) * 0.97;
}

void CanvasItem::setView(QPointF centre, double zoom)
{
    const bool zoomed = !qFuzzyCompare(zoom, m_zoom);
    m_zoom = zoom;
    m_offset = QPointF(width() / 2, height() / 2) - centre * zoom;
    if (zoomed)
        zoomChanged();
    update();
}

void CanvasItem::zoomChanged()
{
    m_settle.start();
    // During long zooms, do not let detail drift too far from what is shown.
    if (m_zoom > m_detail * 2 || m_zoom < m_detail / 2)
        m_detail = m_zoom;
    emit changed();
}

void CanvasItem::zoomAt(QPointF p, double factor)
{
    const QPointF anchor = toWorld(p);
    m_zoom = std::clamp(m_zoom * factor, 0.02, 20.0);
    m_offset = p - anchor * m_zoom;
    zoomChanged();
    update();
}

QSGNode *CanvasItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = static_cast<CanvasNode *>(old);
    if (root && root->generation != m_generation) {
        delete root;
        root = nullptr;
    }
    if (!root) {
        root = new CanvasNode;
        root->generation = m_generation;
    }
    const double dpr = window()->effectiveDevicePixelRatio();
    m_sync = {};

    QMatrix4x4 matrix;
    matrix.translate(float(m_offset.x()), float(m_offset.y()));
    matrix.scale(float(m_zoom));
    if (matrix != root->matrix())
        root->setMatrix(matrix);

    QElapsedTimer timer;
    timer.start();
    const auto ms = [&] { return double(timer.nsecsElapsed()) / 1e6; };

    // Cull to a rectangle larger than the view, so small pans change nothing.
    const QRectF view(toWorld({0, 0}), toWorld({width(), height()}));
    const bool tooBig = root->culled.width() > view.width() * 4;
    if (root->known != m_elements.size() || !root->culled.contains(view) || tooBig) {
        root->culled = view.adjusted(-view.width() / 2, -view.height() / 2, view.width() / 2, view.height() / 2);
        root->known = m_elements.size();
        root->nodes.resize(m_elements.size(), nullptr);
        root->visible = 0;
        QSGNode *next = root->live;
        for (size_t i = m_elements.size(); i-- > 0;) {
            ElementNode *&node = root->nodes[i];
            if (!root->culled.intersects(m_elements[i].bounds)) {
                if (node && node->parent())
                    root->removeChildNode(node);
                continue;
            }
            ++root->visible;
            if (!node) {
                node = new ElementNode;
                node->build(m_elements[i], m_detail * dpr);
                ++m_sync.built;
            }
            if (!node->parent()) {
                if (next)
                    root->insertChildNodeBefore(node, next);
                else
                    root->appendChildNode(node);
            }
            next = node;
        }
    }

    // Bring stale detail up to date a few milliseconds per frame.
    const double wanted = m_detail * dpr;
    bool unfinished = false;
    for (size_t i = 0; i < root->nodes.size(); ++i) {
        ElementNode *node = root->nodes[i];
        if (!node || !node->parent())
            continue;
        if (std::abs(std::log2(node->detail / wanted)) > 0.25) {
            if (ms() > kRebuildBudgetMs) {
                unfinished = true;
                break;
            }
            node->build(m_elements[i], wanted);
            ++m_sync.rebuilt;
        }
        m_sync.vertices += node->geometry()->vertexCount();
    }
    if (unfinished)
        QMetaObject::invokeMethod(this, [this] { update(); }, Qt::QueuedConnection);

    if (m_drawing && !m_live.empty()) {
        Element e;
        e.paths = {m_live};
        e.color = QColor("#1e1e1e");
        e.width = 3;
        if (!root->live) {
            root->live = new ElementNode;
            root->appendChildNode(root->live);
        }
        root->live->build(e, m_zoom * dpr);
    } else if (root->live) {
        delete root->live; // detaches itself
        root->live = nullptr;
    }
    m_sync.buildMs = ms();
    m_sync.visible = root->visible;
    return root;
}

void CanvasItem::mousePressEvent(QMouseEvent *e)
{
    forceActiveFocus();
    m_last = e->position();
    if (e->button() == Qt::MiddleButton || m_space) {
        m_panning = true;
    } else {
        m_drawing = true;
        m_live = {toWorld(e->position())};
        update();
    }
}

void CanvasItem::mouseMoveEvent(QMouseEvent *e)
{
    if (m_panning) {
        m_offset += e->position() - m_last;
        m_last = e->position();
    } else if (m_drawing) {
        m_live.push_back(toWorld(e->position()));
    }
    update();
}

void CanvasItem::mouseReleaseEvent(QMouseEvent *)
{
    m_panning = false;
    finishStroke();
}

void CanvasItem::mouseUngrabEvent()
{
    m_panning = false;
    finishStroke();
}

void CanvasItem::finishStroke()
{
    if (!m_drawing)
        return;
    m_drawing = false;
    // Average neighbours to remove hand jitter, then drop redundant points.
    Path smooth = m_live;
    for (size_t i = 1; i + 1 < m_live.size(); ++i)
        smooth[i] = (m_live[i - 1] + 2 * m_live[i] + m_live[i + 1]) / 4;
    Element e;
    e.paths = {simplified(smooth, 0.5 / m_zoom)};
    e.color = QColor("#1e1e1e");
    e.width = 3;
    e.updateBounds();
    m_elements.push_back(std::move(e));
    m_live.clear();
    emit changed();
    update();
}

void CanvasItem::wheelEvent(QWheelEvent *e)
{
    // Touchpad scrolling arrives with scroll phases on Wayland; wheels do not.
    const bool touchpad = e->phase() != Qt::NoScrollPhase;
    if (touchpad && !(e->modifiers() & Qt::ControlModifier)) {
        m_offset += e->pixelDelta().isNull() ? QPointF(e->angleDelta()) / 4 : QPointF(e->pixelDelta());
        update();
    } else {
        zoomAt(e->position(), std::pow(1.0015, e->angleDelta().y()));
    }
    e->accept();
}

bool CanvasItem::event(QEvent *e)
{
    if (e->type() == QEvent::NativeGesture) {
        auto *g = static_cast<QNativeGestureEvent *>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture) {
            zoomAt(g->position(), 1 + g->value());
            return true;
        }
    }
    return QQuickItem::event(e);
}

void CanvasItem::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space) {
        m_space = true;
        setCursor(Qt::OpenHandCursor);
    } else {
        e->ignore();
    }
}

void CanvasItem::keyReleaseEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        m_space = false;
        unsetCursor();
    }
}
