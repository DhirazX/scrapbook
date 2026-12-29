#pragma once
#include "journal/markdownhighlighter.h"

#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QVariantMap>

#include <functional>

class QKeyEvent;
class QTextDocument;

namespace scrapbook {

// Turns one TextEdit into the Markdown editor used for journal entries and page notes:
// live styling, even lines and list keys. Knows nothing about files.
class MarkdownEditor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Belongs to whatever saves its text")
    Q_PROPERTY(QQuickItem *item READ item WRITE setItem NOTIFY itemChanged)
    // Changing either clears undo history, since it restyles the whole text.
    Q_PROPERTY(int lineHeight READ lineHeight WRITE setLineHeight NOTIFY metricsChanged)
    Q_PROPERTY(int textSize READ textSize WRITE setTextSize NOTIFY metricsChanged)
    // A [[link]] being typed: from "[[" until it is closed, picked or left.
    Q_PROPERTY(bool linking READ linking NOTIFY linkingChanged)
    Q_PROPERTY(QString linkQuery READ linkQuery NOTIFY linkingChanged)
    Q_PROPERTY(int linkStart READ linkStart NOTIFY linkingChanged) // after the brackets
    // Whether there is something to pick; only then do the arrows, Enter and Tab go there.
    Q_PROPERTY(bool linkChoices MEMBER m_linkChoices NOTIFY linkChoicesChanged)

public:
    explicit MarkdownEditor(QObject *parent = nullptr);
    ~MarkdownEditor() override;

    QQuickItem *item() const { return m_item; }
    void setItem(QQuickItem *item); // shows the current text in it
    int lineHeight() const { return m_lineHeight; }
    void setLineHeight(int height);
    int textSize() const { return m_textSize; }
    void setTextSize(int size);
    // For text that is not Markdown: nothing is styled and no key makes lists.
    void setPlain(bool plain);
    Q_INVOKABLE void setColors(const QColor &faint, const QColor &accent);

    // Stays right without an item, and after the item has been destroyed.
    QString text() const { return m_text; }
    // Replaces the text without announcing an edit; forgets undo. The caret goes to the end if none is given.
    void load(const QString &text, bool readOnly = false, int caret = -1);
    // Changes the first line as an edit that can be undone; the caret stays with its text.
    void replaceStart(qsizetype length, const QString &with);
    // Any other change of ours: one undo step, with the caret after it.
    void replace(qsizetype from, qsizetype to, const QString &with);
    int caret() const;
    void setCaret(int position);

    // Turns on links between pages. `exists` tells whether a link leads anywhere.
    void setLinks(std::function<bool(const QString &)> exists);
    void restyleLinks(); // after that may have changed
    bool linking() const { return m_linkStart >= 0; }
    QString linkQuery() const { return m_linkQuery; }
    int linkStart() const { return m_linkStart; }
    Q_INVOKABLE void endLinking();
    // The link around a position; empty if none. Always {start, end, from, to}: all of it, and the
    // words that show. To a page also {text, exists}, to the web {url}.
    Q_INVOKABLE QVariantMap linkAt(int position) const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;

    // The text it is shown in, for whatever is laid over it; null without an item.
    QTextDocument *document() const;
    // Whether a line shows how it is written, as the one with the caret does.
    bool showsSigns(int position) const { return m_highlighter.showsSigns(position); }
    int taskWidth() const { return m_highlighter.taskWidth(); }
    // Ticks the task whose box begins there, or takes the tick back; the caret stays.
    Q_INVOKABLE bool toggleTask(int position);

signals:
    void edited(); // by the user; the text really differs
    void loadStarted();
    void loadEnded();
    void caretUsed(); // by a key that is dealt with here
    void itemChanged();
    void metricsChanged();
    void linkingChanged();
    void linkChoicesChanged();
    void linkMoved(int step);                 // up or down among the choices
    void linkChosen();                        // take the current one
    void linkClosed(const QString &text);     // by typing "]]"
    void linkFollowed(const QString &text);   // Ctrl+Enter in a link
    void webFollowed(const QString &address);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Q_SLOT void restyleTasks();
    Q_SLOT void followCaret(); // whose surroundings show their signs
    void applyLineHeight();
    void readBack();
    void startLinking();
    Q_SLOT void followLinking();
    bool handleLinkKey(const QKeyEvent &key);

    MarkdownHighlighter m_highlighter;
    QPointer<QQuickItem> m_item;
    QString m_text;
    bool m_readOnly = false;
    bool m_loading = false;
    std::function<bool(const QString &)> m_linkExists;
    int m_linkStart = -1;
    QString m_linkQuery;
    bool m_linkChoices = false;
    int m_lineHeight = 38;
    int m_textSize = 22;
    bool m_plain = false;
    bool m_pressed = false; // by the mouse
};

}
