#include "journal/markdowneditor.h"

#include "common/config.h"
#include "journal/linktext.h"
#include "journal/listediting.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>
#include <utility>

namespace scrapbook {

MarkdownEditor::MarkdownEditor(QObject *parent) : QObject(parent) { m_highlighter.setLive(true); }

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
    endLinking();
    if (m_item) {
        disconnect(m_item, nullptr, this, nullptr);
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
        connect(item, SIGNAL(fontChanged(QFont)), this, SLOT(restyleTasks()));
        connect(item, SIGNAL(cursorPositionChanged()), this, SLOT(followCaret()));
        connect(item, SIGNAL(activeFocusChanged(bool)), this, SLOT(followCaret()));
        if (m_linkExists)
            connect(item, SIGNAL(cursorPositionChanged()), this, SLOT(followLinking()));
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
    const qsizetype more = raw.size() - m_text.size();
    m_text = raw;
    if (linking())
        followLinking();
    else if (m_linkExists && more == 1 && !doc->isRedoAvailable()) // typed, not brought back by undo
        startLinking();
    emit edited();
}

void MarkdownEditor::load(const QString &text, bool readOnly, int caret)
{
    endLinking();
    m_readOnly = readOnly;
    m_text = text;
    QTextDocument *doc = document();
    if (!doc)
        return;
    m_loading = true;
    emit loadStarted();
    // Load through the TextEdit, not the document: only then does Qt notice long
    // text and draw just the visible part (1.4 ms instead of 28 ms per key).
    // Cleared first, because it ignores text differing only in kinds of space.
    m_item->setProperty("text", QString());
    m_item->setProperty("text", text);
    applyLineHeight(); // and forget the previous text's undo history
    setCaret(caret < 0 ? doc->characterCount() - 1 : caret);
    m_item->setProperty("readOnly", readOnly);
    followCaret();
    // As the editor holds it, so only real edits count as changes.
    m_text = doc->toRawText();
    m_text.replace(QChar::ParagraphSeparator, u'\n');
    m_loading = false;
    emit loadEnded();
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

void MarkdownEditor::replace(qsizetype from, qsizetype to, const QString &with)
{
    if (QTextDocument *doc = document()) {
        QTextCursor cursor(doc);
        cursor.beginEditBlock();
        cursor.setPosition(int(from));
        cursor.setPosition(int(to), QTextCursor::KeepAnchor);
        cursor.insertText(with);
        cursor.endEditBlock();
        m_item->setProperty("cursorPosition", int(from + with.size()));
        return;
    }
    m_text.replace(from, to - from, with);
    emit edited();
}

void MarkdownEditor::setLinks(std::function<bool(const QString &)> exists)
{
    m_linkExists = std::move(exists);
    m_highlighter.setLinks(m_linkExists);
}

void MarkdownEditor::restyleLinks()
{
    const bool wasLoading = std::exchange(m_loading, true); // the text stays the same
    m_highlighter.rehighlightLinks();
    m_loading = wasLoading;
}

void MarkdownEditor::followCaret()
{
    // Not while the mouse is down: words would slide away under it and end up selected.
    if (!m_item || m_pressed)
        return;
    const bool wasLoading = std::exchange(m_loading, true); // the text stays the same
    m_highlighter.setCaret(m_item->hasActiveFocus() && !m_readOnly ? caret() : -1);
    m_loading = wasLoading;
}

void MarkdownEditor::restyleTasks()
{
    const bool wasLoading = std::exchange(m_loading, true); // the text stays the same
    m_highlighter.rehighlightTasks();
    m_loading = wasLoading;
}

bool MarkdownEditor::toggleTask(int position)
{
    return document() && !m_item->property("readOnly").toBool() && scrapbook::toggleTask(document(), position);
}

void MarkdownEditor::startLinking()
{
    const int at = caret();
    const QTextBlock block = document()->findBlock(at);
    const QString before = block.text().left(at - block.position());
    if (!before.endsWith(QLatin1String("[[")) || before.endsWith(QLatin1String("[[["))
        || block.userState() == InsideFence || before.count(u'`') % 2 != 0)
        return;
    m_linkStart = at;
    m_linkQuery.clear();
    emit linkingChanged();
}

void MarkdownEditor::followLinking()
{
    if (!linking() || m_loading)
        return;
    const int at = caret();
    const QTextBlock block = document()->findBlock(at);
    const int start = m_linkStart - block.position();
    const QString before = block.text().left(at - block.position());
    if (start < 2 || start > before.size() || QStringView(before).sliced(start - 2, 2) != QLatin1String("[["))
        return endLinking();
    QString typed = before.sliced(start);
    if (typed.endsWith(QLatin1String("]]"))) {
        const QString text = typed.chopped(2).simplified();
        endLinking();
        if (!text.isEmpty() && !text.contains(u'[') && !text.contains(u']'))
            emit linkClosed(text);
        return;
    }
    if (typed.endsWith(u']'))
        typed.chop(1); // the first of two
    // "[[ " is how shell scripts begin a test, not a name.
    if (typed.startsWith(u' ') || typed.contains(u'[') || typed.contains(u']') || typed.size() > 200)
        return endLinking();
    if (typed == m_linkQuery)
        return;
    m_linkQuery = typed;
    emit linkingChanged();
}

void MarkdownEditor::endLinking()
{
    if (!linking())
        return;
    m_linkStart = -1;
    m_linkQuery.clear();
    emit linkingChanged();
}

QVariantMap MarkdownEditor::linkAt(int position) const
{
    const QTextDocument *doc = document();
    if (!doc)
        return {};
    const QTextBlock block = doc->findBlock(position);
    if (!block.isValid() || block.userState() == InsideFence)
        return {};
    const int at = position - block.position();
    for (const WebSpan &span : webLinksInLine(block.text())) {
        if (at >= span.start && at <= span.end && (!m_plain || span.bare()))
            return {{QStringLiteral("url"), QString::fromLatin1(span.url.toEncoded())},
                    {QStringLiteral("start"), int(block.position() + span.start)}, {QStringLiteral("end"), int(block.position() + span.end)},
                    {QStringLiteral("from"), int(block.position() + span.from)}, {QStringLiteral("to"), int(block.position() + span.to)}};
    }
    if (!m_linkExists)
        return {};
    for (const LinkSpan &span : linksInLine(block.text())) {
        const auto start = block.position() + span.outerStart(), end = block.position() + span.outerEnd();
        if (position >= start && position <= end)
            return {{QStringLiteral("text"), span.text}, {QStringLiteral("start"), int(start)},
                    {QStringLiteral("end"), int(end)}, {QStringLiteral("from"), int(start + 2)}, {QStringLiteral("to"), int(end - 2)}, {QStringLiteral("exists"), m_linkExists(span.text)}};
    }
    return {};
}

void MarkdownEditor::copyToClipboard(const QString &text) const { QGuiApplication::clipboard()->setText(text); }

bool MarkdownEditor::handleLinkKey(const QKeyEvent &key)
{
    const auto mods = key.modifiers() & ~Qt::KeypadModifier;
    const bool enter = key.key() == Qt::Key_Return || key.key() == Qt::Key_Enter;
    if (enter && mods == Qt::ControlModifier) {
        const QVariantMap link = linkAt(caret());
        if (link.isEmpty())
            return false;
        if (link.contains(QStringLiteral("url")))
            emit webFollowed(link[QStringLiteral("url")].toString());
        else
            emit linkFollowed(link[QStringLiteral("text")].toString());
        return true;
    }
    if (!linking() || mods != Qt::NoModifier)
        return false;
    if (key.key() == Qt::Key_Escape) {
        endLinking();
        return true;
    }
    if (!m_linkChoices)
        return false;
    if (key.key() == Qt::Key_Up || key.key() == Qt::Key_Down)
        emit linkMoved(key.key() == Qt::Key_Up ? -1 : 1);
    else if (enter || key.key() == Qt::Key_Tab)
        emit linkChosen();
    else
        return false;
    return true;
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

void MarkdownEditor::setPlain(bool plain)
{
    m_plain = plain;
    const bool wasLoading = std::exchange(m_loading, true); // the text stays the same
    m_highlighter.setPlain(plain);
    m_loading = wasLoading;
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

// Ctrl+Space. On a Mac that is Cmd+Space, which searches the computer: there it is Cmd+L, or the
// Ctrl key (Meta to Qt) with Space, where that does not change the keyboard's language.
static bool isTick(int key, Qt::KeyboardModifiers mods)
{
    if (likeMac())
        return (key == Qt::Key_L && mods == Qt::ControlModifier) || (key == Qt::Key_Space && mods == Qt::MetaModifier);
    return key == Qt::Key_Space && mods == Qt::ControlModifier;
}

bool MarkdownEditor::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_item && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease
                              || event->type() == QEvent::UngrabMouse)) {
        m_pressed = event->type() == QEvent::MouseButtonPress;
        if (!m_pressed) // once the text has dealt with it
            QMetaObject::invokeMethod(this, &MarkdownEditor::followCaret, Qt::QueuedConnection);
    }
    if (watched != m_item || event->type() != QEvent::KeyPress
        || m_item->property("readOnly").toBool())
        return QObject::eventFilter(watched, event);

    const auto *key = static_cast<QKeyEvent *>(event);
    if (handleLinkKey(*key))
        return true;
    const auto mods = key->modifiers() & ~Qt::KeypadModifier;
    const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;

    const int caret = m_item->property("cursorPosition").toInt();
    const int start = m_item->property("selectionStart").toInt();
    const int end = m_item->property("selectionEnd").toInt();
    QTextCursor cursor(document());
    cursor.setPosition(caret == start ? end : start);
    cursor.setPosition(caret, QTextCursor::KeepAnchor);

    bool handled = false;
    if (m_plain && !(enter && mods == Qt::ShiftModifier)) {
        return QObject::eventFilter(watched, event);
    } else if (enter && mods == Qt::NoModifier) {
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
    } else if (isTick(key->key(), mods)) {
        handled = handleTick(cursor);
    }
    if (!handled)
        return QObject::eventFilter(watched, event);

    if (cursor.hasSelection())
        QMetaObject::invokeMethod(m_item, "select", cursor.anchor(), cursor.position());
    else
        m_item->setProperty("cursorPosition", cursor.position());
    emit caretUsed();
    return true;
}

}
