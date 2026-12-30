#pragma once
#include "board/boarddocument.h"
#include "board/picturestore.h"

#include <QColor>
#include <QFutureWatcher>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

#include <deque>
#include <memory>
#include <vector>

class QMimeData;

namespace scrapbook {

class PictureCache;

// Shows a board and turns mouse, touchpad and keys into edits of its document.
// Drags are previewed here and reach the document once, on release.
class BoardCanvas : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(scrapbook::BoardDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(bool editable MEMBER m_editable NOTIFY editableChanged)
    Q_PROPERTY(Tool tool READ tool WRITE setTool NOTIFY toolChanged)
    // Style for new elements. Setting one also restyles the selection, as one undo step;
    // selecting a single element adopts its style.
    Q_PROPERTY(int color READ color WRITE setColor NOTIFY styleChanged) // Element::Color
    Q_PROPERTY(int thickness READ thickness WRITE setThickness NOTIFY styleChanged)
    Q_PROPERTY(bool filled READ filled WRITE setFilled NOTIFY styleChanged)
    // What each Element::Color looks like in the current theme, and the interface accent.
    Q_PROPERTY(QList<QColor> palette READ palette WRITE setPalette NOTIFY paletteChanged OVERRIDE)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY paletteChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY paletteChanged)
    Q_PROPERTY(QString pictureFolder MEMBER m_pictureFolder NOTIFY pictureFolderChanged) // of a PictureStore
    Q_PROPERTY(QString page MEMBER m_page NOTIFY pageChanged) // whose board this is; a picture only goes where it was asked for
    Q_PROPERTY(bool addingPictures READ addingPictures NOTIFY picturesChanged)
    Q_PROPERTY(QString pictureProblem READ pictureProblem NOTIFY picturesChanged) // why one could not be added
    Q_PROPERTY(bool pictureOver READ pictureOver NOTIFY pictureOverChanged)       // held over the board, or its notes
    Q_PROPERTY(qreal zoom READ zoom NOTIFY viewChanged)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged)

public:
    enum Tool { Select, Pen, Rectangle, Arrow, Text, Eraser };
    Q_ENUM(Tool)

    explicit BoardCanvas(QQuickItem *parent = nullptr);
    ~BoardCanvas() override;

    bool addingPictures() const { return !m_asked.empty(); }
    QString pictureProblem() const { return m_pictureProblem; }
    bool pictureOver() const { return m_pictureOver; }

    BoardDocument *document() const { return m_document; }
    void setDocument(BoardDocument *document);
    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    int color() const { return m_color; }
    void setColor(int color);
    int thickness() const { return m_thickness; }
    void setThickness(int thickness);
    bool filled() const { return m_filled; }
    void setFilled(bool filled);
    QList<QColor> palette() const { return m_palette; }
    void setPalette(const QList<QColor> &palette);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &accent);
    QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString &family);
    qreal zoom() const { return m_zoom; }
    int selectionCount() const { return int(m_selection.size()); }

    Q_INVOKABLE void zoomBy(qreal factor);  // about the centre
    Q_INVOKABLE void resetView();           // 100%, content (or origin) centred
    Q_INVOKABLE void zoomToFit();           // never above 100%
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void deleteSelection();
    Q_INVOKABLE void duplicateSelection();
    // Finishes any drag or text edit, keeping it. Call before saving or leaving.
    Q_INVOKABLE void finish();

    // Pictures; in boardpictures.cpp. They are read in the background, and appear when ready.
    Q_INVOKABLE void addPictures(const QList<QUrl> &files, const QString &page); // `page` as it was when asking
    // Pastes onto the board if there is a picture, and not also words, to paste.
    Q_INVOKABLE bool pastePictures();
    // finish(), and waits for pictures on their way. Call before leaving the page. False if
    // one of them could not be added; then there is a pictureProblem.
    Q_INVOKABLE bool finishPictures();
    Q_INVOKABLE void forgetPictureProblem() { setPictureProblem({}); }

    Q_INVOKABLE QPointF toBoard(QPointF item) const;
    Q_INVOKABLE QPointF toItem(QPointF board) const;

    // Text is typed in a QML editor laid over the canvas. The canvas asks for it with
    // textEditRequested() and hides the element meanwhile; the editor answers with one
    // commitText(). An empty text removes the element, or adds none.
    // What has been typed so far, so that autosave can include it.
    Q_INVOKABLE void draftText(const QString &text);
    Q_INVOKABLE void commitText(const QString &id, QPointF boardPos, const QString &text, QSizeF size);

signals:
    void documentChanged();
    void editableChanged();
    void toolChanged();
    void styleChanged();
    void paletteChanged();
    void pictureFolderChanged();
    void pageChanged();
    void picturesChanged();
    void pictureOverChanged();
    void pictureWanted(); // by key: the interface should let the user choose files
    void viewChanged();
    void selectionChanged();
    // `id` is empty for new text. pos is in board units; fontSize too.
    void textEditRequested(const QString &id, QPointF boardPos, const QString &text, qreal fontSize, const QColor &color);
    void finishTextRequested(); // finish() wants the editor to commit now

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;
    bool event(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    enum Gesture { NoGesture, Panning, Drawing, Shaping, Erasing, Pressed, Moving, Resizing, Banding };
    // Handles 0 to 7 go clockwise from the top left; an arrow has its two ends instead.
    enum Handle { NoHandle = -1, TopLeft, Top, TopRight, Right, BottomRight, Bottom, BottomLeft, Left, Tail, Tip };
    enum class ViewRequest { None, Reset, Fit };

    void onDocumentChanged(const QSet<QString> &ids);
    void onLoaded();
    Tool activeTool() const { return m_editable ? m_tool : Select; }
    const Element *hitTest(QPointF board) const;
    Handle handleAt(QPointF item) const;
    std::vector<std::pair<Handle, QPointF>> handles() const; // in item coordinates
    const Element *singleSelected() const;
    QRectF selectionBounds() const; // in board units, following a drag
    void select(const QSet<QString> &ids);

    void continueGesture();
    void endGesture();    // keeps the result
    void cancelGesture(); // as if it never began
    void startMoving();
    void resizeTo(QPointF board);
    void eraseAlong(QPointF a, QPointF b);
    void setFloating(const QList<Element> &elements, bool hideOriginals);
    Element newElement(Element::Type type, QPointF pos) const;
    Element strokeFrom(const QList<QPointF> &points, bool final) const;

    void beginText(const Element &element, bool isNew);
    bool endText(); // true if text was being edited
    void addAndSelect(const QList<Element> &elements);
    void copySelection() const;
    void paste();
    QPointF keptInView(const QRectF &box, QPointF by) const; // so much of a move that nothing leaves the view
    void addWords(const QString &text, QPointF centre);
    QPointF pasteSpot(); // under the pointer, or in the middle; repeated pastes step aside
    template <typename Change> void restyle(Change change);

    friend class PictureCatcher;
    struct Asked { // for pictures, by one paste, drop or choice
        QPointer<BoardDocument> document;
        QString page;
        QString folder;
        QPointF centre;
        QSizeF view; // in board units
        double gap;
        QStringList names; // for messages; empty for a picture that was not a file
        QFuture<QList<PictureStore::Added>> done;
    };
    void setUpPictures();
    bool addFrom(const QMimeData *data, QPointF centre); // false if there is no picture in it
    bool placeNext();
    void setPictureProblem(const QString &problem);
    void setPictureOver(bool over);
    void dragOver(QDropEvent *event);
    void dropAt(QDropEvent *event, QPointF board);
    QMimeData *copiedPicture(const Element &element) const;

    void applyView(QPointF offset, qreal zoom);
    void zoomAt(QPointF item, qreal factor);
    void fulfilViewRequest();
    void updateCursor();
    bool handleKey(QKeyEvent *event, bool onlyAsk);

    QColor lineColor(const Element &element) const;
    QColor fillColor(const Element &element) const;

    QPointer<BoardDocument> m_document;
    bool m_editable = true;
    Tool m_tool = Pen;
    int m_color = 0;
    int m_thickness = 1;
    bool m_filled = false;
    QList<QColor> m_palette;
    QColor m_accent;
    QString m_fontFamily;
    QString m_pictureFolder;
    qreal m_zoom = 1;
    QSet<QString> m_selection;

    QPointF m_offset; // where the board's origin is, in item coordinates
    qreal m_detail = 1; // zoom that curves are currently built for
    QTimer m_settle;
    ViewRequest m_viewRequest = ViewRequest::Reset;

    Gesture m_gesture = NoGesture;
    QPointF m_pressItem;
    QPointF m_lastItem;
    Qt::KeyboardModifiers m_modifiers;
    bool m_space = false;
    bool m_scrollZooms = false; // Ctrl was held when the fingers let go of the touchpad
    bool m_hovering = false;
    QList<QPointF> m_stroke; // raw board points of the pen
    Element m_shape;         // rectangle or arrow being drawn
    Handle m_handle = NoHandle;
    QString m_pressedId;     // element under the press, if any
    bool m_duplicating = false;
    QList<Element> m_originals; // what a move or resize started from
    QRectF m_boxBefore;
    QRectF m_boxNow;
    QRectF m_band;
    QSet<QString> m_selectionBefore;
    QSet<QString> m_fading; // touched by the eraser

    bool m_editingText = false;
    bool m_textIsNew = false;
    Element m_textElement;
    QPointF m_pastedAt;
    int m_pastes = -1; // none yet, wherever that was

    QString m_page;
    std::deque<Asked> m_asked;
    QFutureWatcher<QList<PictureStore::Added>> m_pictureWatcher; // of the first of them
    QThreadPool m_pictureThread;
    QString m_pictureProblem;
    bool m_pictureOver = false;

    // Elements shown above the board while they are being drawn or dragged.
    QList<Element> m_floating;
    QPointF m_floatOffset;
    QSet<QString> m_hidden;

    // What the next updatePaintNode has to do.
    bool m_reset = true;
    bool m_orderChanged = true;
    bool m_recolored = false;
    bool m_floatChanged = false;
    QSet<QString> m_touched;

    std::unique_ptr<PictureCache> m_pictures; // none until a page has a picture
};

// Lies behind the notes: a picture dropped there goes onto the board beside them.
class PictureCatcher : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(scrapbook::BoardCanvas *canvas MEMBER m_canvas NOTIFY canvasChanged)

public:
    explicit PictureCatcher(QQuickItem *parent = nullptr) : QQuickItem(parent) { setFlag(ItemAcceptsDrops); }

signals:
    void canvasChanged();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    QPointer<BoardCanvas> m_canvas;
};

}
