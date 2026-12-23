#include "journal/markdowneditor.h"

#include "journal/listediting.h"

#include <QKeyEvent>
#include <QQuickTextDocument>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>
#include <utility>

namespace scrapbook {

MarkdownEditor::MarkdownEditor(QObject *parent) : QObject(parent) {}

MarkdownEditor::~MarkdownEditor()
{
    // Detaching the highlighter changes the document; stop listening first.
    if (auto *doc = document())
        disconnect(doc, nullptr, this, nullptr);
    m_highlighter.setDocument(nullptr);
}

QTextDocument *MarkdownEditor::document() const
{
    if (!m_item)
        return nullptr;
    auto *quick = m_item->property("textDocument").value<QQuickTextDocument *>();
    return quick ? quick->textDocument() : nullptr;
}

void MarkdownEditor::setItem(QQuickItem *item)
{
    if (m_item == item)
        return;
    if (m_item) {
        m_item->removeEventFilter(this);
        if (auto *doc = document())
            disconnect(doc, nullptr, this, nullptr);
        m_highlighter.setDocument(nullptr);
    }
    m_item = item;
    m_highlighter.setDocument(document());
    if (auto *doc = document()) {
        item->installEventFilter(this);
        load(m_text, m_readOnly);
        connect(doc, &QTextDocument::contentsChanged, this, &MarkdownEditor::readBack);
    }
    emit itemChanged();
}

void MarkdownEditor::readBack()
{
    const QTextDocument *doc = document();
    if (m_loading || !doc)
        return;
    // Not toPlainText(), which silently turns non-breaking spaces into normal ones.
    QString raw = doc->toRawText();
    raw.replace(QChar::ParagraphSeparator, u'\n');
    if (raw == m_text)
        return; // restyling also reports a change
    m_text = raw;
    emit edited();
}

void MarkdownEditor::load(const QString &text, bool readOnly)
{
    m_readOnly = readOnly;
    m_text = text;
    QTextDocument *doc = document();
    if (!doc)
        return;
    m_loading = true;
    // Load through the TextEdit, not the document: only then does Qt notice long
    // text and draw just the visible part (1.4 ms instead of 28 ms per key).
    // Cleared first, because it ignores text differing only in kinds of space.
    m_item->setProperty("text", QString());
    m_item->setProperty("text", text);
    applyLineHeight(); // and forget the previous text's undo history
    m_item->setProperty("cursorPosition", doc->characterCount() - 1);
    m_item->setProperty("readOnly", readOnly);
    // As the editor holds it, so only real edits count as changes.
    m_text = doc->toRawText();
    m_text.replace(QChar::ParagraphSeparator, u'\n');
    m_loading = false;
}

void MarkdownEditor::replaceStart(qsizetype length, const QString &with)
{
    if (QTextDocument *doc = document()) {
        QTextCursor cursor(doc);
        cursor.setPosition(int(length), QTextCursor::KeepAnchor);
        cursor.insertText(with); // new lines take the look of the one they come from
        return;
    }
    m_text.replace(0, length, with);
    emit edited();
}

int MarkdownEditor::caret() const { return m_item ? m_item->property("cursorPosition").toInt() : 0; }

void MarkdownEditor::setCaret(int position)
{
    if (const QTextDocument *doc = document())
        m_item->setProperty("cursorPosition", std::clamp(position, 0, doc->characterCount() - 1));
}

void MarkdownEditor::setLineHeight(int height)
{
    if (height == m_lineHeight || height <= 0)
        return;
    m_lineHeight = height;
    applyLineHeight();
    emit metricsChanged();
}

void MarkdownEditor::setTextSize(int size)
{
    if (size == m_textSize || size <= 0)
        return;
    m_textSize = size;
    m_highlighter.setBaseSize(size);
    emit metricsChanged();
}

void MarkdownEditor::setColors(const QColor &faint, const QColor &accent)
{
    m_highlighter.setColors(faint, accent);
}

void MarkdownEditor::applyLineHeight()
{
    QTextDocument *doc = document();
    if (!doc)
        return;
    const bool wasLoading = std::exchange(m_loading, true);
    doc->setUndoRedoEnabled(false); // also clears the history
    QTextBlockFormat block;
    block.setLineHeight(m_lineHeight, QTextBlockFormat::FixedHeight);
    QTextCursor cursor(doc);
    cursor.select(QTextCursor::Document);
    cursor.mergeBlockFormat(block);
    doc->setUndoRedoEnabled(true);
    m_loading = wasLoading;
}

bool MarkdownEditor::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_item || event->type() != QEvent::KeyPress
        || m_item->property("readOnly").toBool())
        return QObject::eventFilter(watched, event);

    const auto *key = static_cast<QKeyEvent *>(event);
    const auto mods = key->modifiers() & ~Qt::KeypadModifier;
    const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;

    const int caret = m_item->property("cursorPosition").toInt();
    const int start = m_item->property("selectionStart").toInt();
    const int end = m_item->property("selectionEnd").toInt();
    QTextCursor cursor(document());
    cursor.setPosition(caret == start ? end : start);
    cursor.setPosition(caret, QTextCursor::KeepAnchor);

    bool handled = false;
    if (enter && mods == Qt::NoModifier) {
        handled = handleReturn(cursor);
    } else if (enter && mods == Qt::ShiftModifier) {
        // By default this would insert U+2028, which is not a line break in Markdown.
        cursor.beginEditBlock();
        cursor.removeSelectedText();
        cursor.insertBlock();
        cursor.endEditBlock();
        handled = true;
    } else if (key->key() == Qt::Key_Tab && mods == Qt::NoModifier) {
        handled = handleIndent(cursor);
    } else if (key->key() == Qt::Key_Backtab) {
        handled = handleOutdent(cursor);
    }
    if (!handled)
        return QObject::eventFilter(watched, event);

    if (cursor.hasSelection())
        QMetaObject::invokeMethod(m_item, "select", cursor.anchor(), cursor.position());
    else
        m_item->setProperty("cursorPosition", cursor.position());
    return true;
}

}
