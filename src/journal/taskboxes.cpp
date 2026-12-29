#include "journal/taskboxes.h"

#include "journal/listediting.h"
#include "journal/markdownhighlighter.h"

#include <QAbstractTextDocumentLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGRectangleNode>
#include <QTextBlock>
#include <QTextDocument>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace scrapbook {
namespace {

constexpr int kLooks = 3; // so that boxes under each other are not copies

// Keeps the one texture its children share. A transform, though it moves nothing: under a
// plain node Qt's software renderer does not show children that are added later.
struct BoxesNode : QSGTransformNode {
    std::unique_ptr<QSGTexture> texture;
};

// On a 24 x 24 sheet, as the icons are.
void drawBox(QPainter &painter, int look, bool ticked, const QColor &line, const QColor &tick)
{
    painter.save();
    painter.translate(12, 12);
    painter.rotate(std::array{-1.0, 91.5, 178.0}[size_t(look)]);
    painter.translate(-12, -12);
    QPainterPath box(QPointF(5.2, 5.4));
    box.cubicTo(9.6, 4.9, 14.3, 4.8, 18.8, 5.2);
    box.cubicTo(19.2, 9.7, 19.1, 14.2, 18.7, 18.8);
    box.cubicTo(14.3, 19.2, 9.7, 19.1, 5.3, 18.7);
    box.cubicTo(4.8, 14.2, 4.9, 9.6, 5.5, 4.4);
    painter.setPen(QPen(line, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(box);
    painter.restore();
    if (!ticked)
        return;
    QPainterPath hook(QPointF(8.0, 11.4));
    hook.cubicTo(9.3, 12.8, 10.4, 14.3, 11.4, 16.0);
    hook.cubicTo(13.6, 11.2, 16.6, 6.8, 20.6 + 0.5 * look, 3.0);
    painter.setPen(QPen(tick, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(hook);
}

// One loose dot of the pen, on the same sheet.
void drawBullet(QPainter &painter, int look, const QColor &color)
{
    painter.save();
    painter.translate(12, 12);
    painter.rotate(50.0 * look);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawEllipse(QPointF(0, 0), 3.1, 2.7);
    painter.restore();
}

}

TaskBoxes::TaskBoxes(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton);
    setCursor(Qt::PointingHandCursor);
}

void TaskBoxes::setMarkdown(MarkdownEditor *markdown)
{
    if (m_markdown == markdown)
        return;
    if (m_markdown)
        disconnect(m_markdown, nullptr, this, nullptr);
    m_markdown = markdown;
    if (m_markdown) {
        connect(m_markdown, &MarkdownEditor::itemChanged, this, &TaskBoxes::watch);
        connect(m_markdown, &MarkdownEditor::metricsChanged, this, [this] { m_imageOld = true; follow(); });
    }
    watch();
    emit changed();
}

void TaskBoxes::watch()
{
    if (m_item)
        disconnect(m_item, nullptr, this, nullptr);
    if (m_document)
        disconnect(m_document, nullptr, this, nullptr);
    m_item = m_markdown ? m_markdown->item() : nullptr;
    m_document = m_markdown ? m_markdown->document() : nullptr;
    if (m_item && m_document) {
        connect(m_document, &QTextDocument::contentsChanged, this, &TaskBoxes::follow);
        for (const char *signal : {SIGNAL(contentSizeChanged()), SIGNAL(fontChanged(QFont)), SIGNAL(widthChanged()),
                                   SIGNAL(readOnlyChanged(bool)), SIGNAL(selectionStartChanged()), SIGNAL(selectionEndChanged())})
            connect(m_item, signal, this, SLOT(follow()));
    }
    follow();
}

void TaskBoxes::follow() { polish(); }

void TaskBoxes::setViewTop(qreal top)
{
    m_viewTop = top;
    look();
}

void TaskBoxes::setViewHeight(qreal height)
{
    m_viewHeight = height;
    look();
}

// Scrolling within what is known already costs nothing.
void TaskBoxes::look()
{
    if (m_viewTop < m_from || m_viewTop + m_viewHeight > m_to)
        polish();
    emit changed();
}

void TaskBoxes::setLineColor(const QColor &color)
{
    m_lineColor = color;
    m_imageOld = true;
    polish();
    emit changed();
}

void TaskBoxes::setTickColor(const QColor &color)
{
    m_tickColor = color;
    m_imageOld = true;
    polish();
    emit changed();
}

void TaskBoxes::setSelectionColor(const QColor &color)
{
    m_selectionColor = color;
    update();
    emit changed();
}

void TaskBoxes::itemChange(ItemChange change, const ItemChangeData &data)
{
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) {
        m_imageOld = true;
        polish();
    }
    QQuickItem::itemChange(change, data);
}

// Just before a frame, so that boxes never lag behind their text.
void TaskBoxes::updatePolish()
{
    QList<Box> boxes;
    QList<Mark> marks;
    m_from = m_viewTop - m_viewHeight;
    m_to = m_viewTop + 2 * m_viewHeight;
    if (m_item && m_document && m_viewHeight > 0) {
        const auto *layout = m_document->documentLayout();
        const int first = layout->hitTest(QPointF(0, std::max(0.0, m_from)), Qt::FuzzyHit);
        for (QTextBlock block = m_document->findBlock(std::max(0, first)); block.isValid(); block = block.next()) {
            const QString text = block.text();
            const bool code = block.userState() == InsideFence;
            const auto task = code ? std::nullopt : taskInLine(text);
            const SignSpan sign = code ? SignSpan{} : signInLine(text);
            const QRectF whole = layout->blockBoundingRect(block);
            if (whole.top() > m_to)
                break;
            // A rule that the caret is on shows how it is written.
            if (sign.sign != LineSign::None && !(sign.sign == LineSign::Rule && m_markdown->showsSigns(block.position()))) {
                const int from = block.position() + sign.start, to = from + sign.length;
                Mark mark;
                mark.sign = sign.sign;
                mark.place = rectAt(from);
                mark.look = block.blockNumber() % kLooks;
                if (sign.sign == LineSign::Rule) {
                    mark.place.setRight(m_item->width());
                } else {
                    mark.place.setRight(rectAt(to).left());
                    if (sign.sign == LineSign::Quote)
                        mark.place.setHeight(whole.height()); // beside every line of it
                    else
                        mark.selected = selectedPart(mark.place, from, to);
                }
                mark.drawn = !task || sign.sign != LineSign::Bullet; // a box is enough
                if (mark.drawn || mark.selected.width() > 0)
                    marks.append(mark);
            }
            if (!task)
                continue;
            const int position = block.position() + task->start;
            Box box;
            box.place = rectAt(position);
            box.place.setWidth(m_markdown->taskWidth());
            box.selected = selectedPart(box.place, position, position + TaskBox::length);
            box.position = position;
            box.look = block.blockNumber() % kLooks;
            box.ticked = task->ticked;
            boxes.append(box);
        }
    }
    if (boxes != m_boxes || marks != m_marks) {
        m_boxes = std::move(boxes);
        m_marks = std::move(marks);
        update();
    }
    if (m_imageOld && !(m_boxes.isEmpty() && m_marks.isEmpty())) {
        drawImage();
        update();
    }
}

QRectF TaskBoxes::rectAt(int position) const
{
    QRectF rect;
    QMetaObject::invokeMethod(m_item, "positionToRectangle", qReturnArg(rect), position);
    return rect;
}

QRectF TaskBoxes::selectedPart(const QRectF &place, int from, int to) const
{
    from = std::max(from, m_item->property("selectionStart").toInt());
    to = std::min(to, m_item->property("selectionEnd").toInt());
    if (from >= to)
        return {};
    QRectF part = place;
    part.setLeft(rectAt(from).left());
    part.setRight(rectAt(to).left());
    return part;
}

void TaskBoxes::drawImage()
{
    m_imageOld = false;
    m_textureOld = true;
    const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1;
    const int side = int(std::ceil(m_markdown->taskWidth() * ratio)); // in real pixels
    m_image = QImage(side * kLooks, side * 3, QImage::Format_ARGB32_Premultiplied);
    m_image.fill(Qt::transparent);
    QPainter painter(&m_image);
    painter.setRenderHint(QPainter::Antialiasing);
    for (int look = 0; look < kLooks; ++look) {
        for (const bool ticked : {false, true}) {
            painter.resetTransform();
            painter.translate(side * look, ticked ? side : 0);
            painter.scale(side / 24.0, side / 24.0);
            drawBox(painter, look, ticked, m_lineColor, m_tickColor);
        }
        painter.resetTransform();
        painter.translate(side * look, side * 2);
        painter.scale(side / 24.0, side / 24.0);
        drawBullet(painter, look, m_tickColor);
    }
}

QSGNode *TaskBoxes::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = static_cast<BoxesNode *>(old);
    if (m_boxes.isEmpty() && m_marks.isEmpty()) {
        delete root;
        return nullptr;
    }
    if (!root)
        root = new BoxesNode;
    while (QSGNode *child = root->firstChild())
        delete child;
    if (m_textureOld || !root->texture) {
        root->texture.reset(window()->createTextureFromImage(m_image));
        m_textureOld = false;
    }
    const qreal ratio = window()->effectiveDevicePixelRatio();
    const int side = m_image.height() / 3;
    const auto whole = [ratio](qreal at) { return std::round(at * ratio) / ratio; }; // or it would blur
    const auto fill = [&](const QRectF &rect, const QColor &color) {
        QSGRectangleNode *node = window()->createRectangleNode();
        node->setRect(rect);
        node->setColor(color);
        root->appendChildNode(node);
    };
    QColor faded = m_lineColor;
    faded.setAlphaF(0.55f);
    for (const Mark &mark : std::as_const(m_marks)) {
        if (mark.selected.width() > 0) // over the sign, which a selection makes visible
            fill(mark.selected, m_selectionColor);
        if (!mark.drawn)
            continue;
        const qreal middle = mark.place.top() + mark.place.height() * 0.5;
        if (mark.sign == LineSign::Quote) {
            fill({whole(mark.place.left() - 13), whole(mark.place.top() + 5), 3, mark.place.height() - 8}, m_tickColor);
        } else if (mark.sign == LineSign::Rule) {
            fill({whole(mark.place.left()), whole(middle), mark.place.width(), 2}, faded);
        } else {
            QSGImageNode *image = window()->createImageNode();
            image->setTexture(root->texture.get());
            image->setSourceRect(side * mark.look, side * 2, side, side);
            const qreal size = side / ratio;
            // Around the middle of the small letters.
            image->setRect(whole(mark.place.center().x() - size / 2), whole(mark.place.top() + mark.place.height() * 0.8 - size * 0.76), size, size);
            root->appendChildNode(image);
        }
    }
    for (const Box &box : std::as_const(m_boxes)) {
        if (box.selected.width() > 0) // over the brackets, which a selection makes visible
            fill(box.selected.adjusted(0, 0, 2, 0), m_selectionColor); // the last bracket reaches a little further
        QSGImageNode *image = window()->createImageNode();
        image->setTexture(root->texture.get());
        image->setSourceRect(side * box.look, box.ticked ? side : 0, side, side);
        // Letters stand four fifths down a line; the box sits around their middle.
        const qreal size = side / ratio;
        image->setRect(whole(box.place.left()), whole(box.place.top() + box.place.height() * 0.8 - size * 0.79), size, size);
        root->appendChildNode(image);
    }
    return root;
}

const TaskBoxes::Box *TaskBoxes::boxAt(const QPointF &point) const
{
    const auto it = std::find_if(m_boxes.begin(), m_boxes.end(), [&](const Box &box) { return box.place.contains(point); });
    return it == m_boxes.end() ? nullptr : &*it;
}

bool TaskBoxes::contains(const QPointF &point) const
{
    return m_item && boxAt(point) && !m_item->property("readOnly").toBool();
}

void TaskBoxes::mousePressEvent(QMouseEvent *event)
{
    const Box *box = boxAt(event->position());
    m_pressed = box ? box->position : -1;
    setKeepMouseGrab(true); // from the page, which could be dragged
}

void TaskBoxes::mouseReleaseEvent(QMouseEvent *event)
{
    const Box *box = boxAt(event->position());
    if (box && box->position == m_pressed)
        emit clicked(box->position);
    m_pressed = -1;
}

// The two clicks of a double click count as they are; the text must not see them as one.
void TaskBoxes::mouseDoubleClickEvent(QMouseEvent *event) { event->accept(); }

}
