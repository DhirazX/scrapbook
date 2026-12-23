#pragma once
#include "journal/markdownhighlighter.h"

#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>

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

public:
    explicit MarkdownEditor(QObject *parent = nullptr);
    ~MarkdownEditor() override;

    QQuickItem *item() const { return m_item; }
    void setItem(QQuickItem *item); // shows the current text in it
    int lineHeight() const { return m_lineHeight; }
    void setLineHeight(int height);
    int textSize() const { return m_textSize; }
    void setTextSize(int size);
    Q_INVOKABLE void setColors(const QColor &faint, const QColor &accent);

    // Stays right without an item, and after the item has been destroyed.
    QString text() const { return m_text; }
    // Replaces the text without announcing an edit; forgets undo. The caret goes to the end.
    void load(const QString &text, bool readOnly = false);
    // Changes the first line as an edit that can be undone; the caret stays with its text.
    void replaceStart(qsizetype length, const QString &with);
    int caret() const;
    void setCaret(int position);

signals:
    void edited(); // by the user; the text really differs
    void itemChanged();
    void metricsChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QTextDocument *document() const;
    void applyLineHeight();
    void readBack();

    MarkdownHighlighter m_highlighter;
    QPointer<QQuickItem> m_item;
    QString m_text;
    bool m_readOnly = false;
    bool m_loading = false;
    int m_lineHeight = 38;
    int m_textSize = 22;
};

}
