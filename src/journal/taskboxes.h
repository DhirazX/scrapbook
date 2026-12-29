#pragma once
#include "journal/markdowneditor.h"
#include "journal/markdownhighlighter.h"

#include <QImage>
#include <QPointer>
#include <QQuickItem>

namespace scrapbook {

// Draws what stands for Markdown's signs: bullets, the bars of quotes, rules, and a sketchy box over the "[ ]" of every task in a MarkdownEditor's text, and takes
// the clicks on them. Lies exactly over the TextEdit; anywhere but on a box, clicks go
// through to it. Only the boxes near what is in view exist.
class TaskBoxes : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(scrapbook::MarkdownEditor *markdown READ markdown WRITE setMarkdown NOTIFY changed)
    Q_PROPERTY(qreal viewTop MEMBER m_viewTop WRITE setViewTop NOTIFY changed) // in the text
    Q_PROPERTY(qreal viewHeight MEMBER m_viewHeight WRITE setViewHeight NOTIFY changed)
    Q_PROPERTY(QColor lineColor MEMBER m_lineColor WRITE setLineColor NOTIFY changed)
    Q_PROPERTY(QColor tickColor MEMBER m_tickColor WRITE setTickColor NOTIFY changed)
    Q_PROPERTY(QColor selectionColor MEMBER m_selectionColor WRITE setSelectionColor NOTIFY changed)

public:
    explicit TaskBoxes(QQuickItem *parent = nullptr);

    MarkdownEditor *markdown() const { return m_markdown; }
    void setMarkdown(MarkdownEditor *markdown);
    void setViewTop(qreal top);
    void setViewHeight(qreal height);
    void setLineColor(const QColor &color);
    void setTickColor(const QColor &color);
    void setSelectionColor(const QColor &color);

    bool contains(const QPointF &point) const override; // only the boxes

signals:
    void changed();
    void clicked(int position); // of the opening bracket

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    struct Box {
        QRectF place;    // of the brackets, as tall as their line
        QRectF selected; // the part of it that is selected
        int position = 0;
        int look = 0;
        bool ticked = false;
        bool operator==(const Box &) const = default;
    };
    struct Mark {
        LineSign sign = LineSign::None;
        QRectF place; // of the sign, or for a rule the whole line
        QRectF selected;
        int look = 0;
        bool drawn = true;
        bool operator==(const Mark &) const = default;
    };
    Q_SLOT void follow(); // the text, or how it is laid out, has changed
    void watch();
    void look();
    const Box *boxAt(const QPointF &point) const;
    void drawImage();
    QRectF selectedPart(const QRectF &place, int from, int to) const; // of a sign, by positions
    QRectF rectAt(int position) const;

    QPointer<MarkdownEditor> m_markdown;
    QPointer<QQuickItem> m_item;
    QPointer<QTextDocument> m_document;
    qreal m_viewTop = 0;
    qreal m_viewHeight = 0;
    qreal m_from = 0; // what m_boxes covers
    qreal m_to = 0;
    QList<Box> m_boxes;
    QList<Mark> m_marks;
    int m_pressed = -1;
    QColor m_lineColor;
    QColor m_tickColor;
    QColor m_selectionColor;
    QImage m_image; // every kind of box, side by side
    bool m_imageOld = true;
    bool m_textureOld = true;
};

}
