#include "journal/listediting.h"

#include "journal/markdownhighlighter.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

#include <algorithm>
#include <optional>

namespace scrapbook {

bool FenceTracker::feed(const QString &text)
{
    static const QRegularExpression open(QStringLiteral(R"(^\s*```[^`]*$)"));
    static const QRegularExpression close(QStringLiteral(R"(^\s*```+\s*$)"));
    const bool was = m_inside;
    if ((was ? close : open).matchView(text).hasMatch())
        m_inside = !was;
    return was || m_inside;
}

namespace {

bool insideFence(const QTextBlock &block)
{
    // An attached highlighter has already worked this out.
    if (block.userState() >= 0)
        return block.userState() == InsideFence;
    FenceTracker fence;
    for (QTextBlock b = block.document()->begin(); b.isValid(); b = b.next()) {
        const bool inside = fence.feed(b.text());
        if (b == block)
            return inside;
    }
    return false;
}

// Width in columns, with tab stops every four, as Markdown counts them.
int columns(QStringView text, int from = 0)
{
    int column = from;
    for (const QChar c : text)
        column += c == u'\t' ? 4 - column % 4 : 1;
    return column;
}

// One line taken apart: quote marks, indentation, list marker, checkbox, content.
struct Line {
    QString quote;    // "> " or empty
    int indentLength = 0;
    int indent = 0;   // in columns, after the quote marks
    QString bullet;   // "-", "*" or "+"; empty when numbered or not an item
    qint64 number = -1;
    int numberLength = 0;
    QString delimiter;
    QString gap;
    bool checkbox = false;
    int boxStart = 0;
    int contentIndent = 0; // where children of this item have to start
    int prefixLength = 0;  // everything before the content
    bool blank = false;    // nothing after the quote marks
    bool empty = false;    // no content after the prefix

    bool isNumbered() const { return number >= 0; }
    bool isItem() const { return isNumbered() || !bullet.isEmpty(); }
    int numberStart() const { return int(quote.size()) + indentLength; }

    QString marker(qint64 n) const
    {
        return (isNumbered() ? QString::number(n) + delimiter : bullet) + gap
            + (checkbox ? QStringLiteral("[ ] ") : QString());
    }
    bool sameList(const Line &other) const
    {
        return isNumbered() && other.isNumbered() && indent == other.indent
            && delimiter == other.delimiter && quote.trimmed() == other.quote.trimmed();
    }
};

Line parse(const QString &text)
{
    static const QRegularExpression quoteRe(QStringLiteral(R"(^\s*(?:> ?)+)"));
    static const QRegularExpression ruleRe(QStringLiteral(R"(^\s*([-*_])(\s*\1){2,}\s*$)"));
    static const QRegularExpression itemRe(QStringLiteral(
        R"(^([ \t]*)(?:([-*+])|(\d{1,9})([.)]))([ \t]+)(\[[ xX]\](?:[ \t]+|$))?)"));

    Line line;
    if (const auto m = quoteRe.match(text); m.hasMatch())
        line.quote = m.captured();
    const QString rest = text.mid(line.quote.size());
    while (line.indentLength < rest.size() && (rest[line.indentLength] == u' ' || rest[line.indentLength] == u'\t'))
        ++line.indentLength;
    line.indent = columns(QStringView(rest).first(line.indentLength));
    line.blank = rest.trimmed().isEmpty();
    line.prefixLength = int(line.quote.size());

    if (const auto m = itemRe.match(rest); m.hasMatch() && !ruleRe.matchView(rest).hasMatch()) {
        line.bullet = m.captured(2);
        if (m.hasCaptured(3)) {
            line.number = m.captured(3).toLongLong();
            line.numberLength = int(m.capturedLength(3));
        }
        line.delimiter = m.captured(4);
        line.gap = m.captured(5);
        line.checkbox = m.capturedLength(6) > 0;
        if (line.checkbox)
            line.boxStart = int(line.quote.size() + m.capturedStart(6));
        const int markerEnd = columns(QStringView(rest).first(m.capturedStart(5)));
        const int gapEnd = columns(line.gap, markerEnd);
        // More than four spaces is an indented code block after a one-space gap.
        line.contentIndent = gapEnd - markerEnd > 4 ? markerEnd + 1 : gapEnd;
        line.prefixLength += int(m.capturedLength(0));
    }
    line.empty = QStringView(text).sliced(line.prefixLength).trimmed().isEmpty();
    return line;
}

void replace(const QTextBlock &block, int from, int length, const QString &with)
{
    QTextCursor edit(block);
    edit.setPosition(block.position() + from);
    edit.setPosition(block.position() + from + length, QTextCursor::KeepAnchor);
    edit.insertText(with);
}

// Only touches the indentation itself, so a caret in the text stays put.
void setIndent(const QTextBlock &block, const Line &line, int indent)
{
    const int wanted = std::max(0, indent);
    const auto start = int(line.quote.size());
    if (line.indentLength != line.indent) // contains tabs: rewrite as spaces
        replace(block, start, line.indentLength, QString(wanted, u' '));
    else if (wanted > line.indent)
        replace(block, start, 0, QString(wanted - line.indent, u' '));
    else if (wanted < line.indent)
        replace(block, start, line.indent - wanted, {});
}

// Returns how much wider the marker became.
int setNumber(const QTextBlock &block, const Line &line, qint64 number)
{
    if (line.number == number)
        return 0;
    const QString digits = QString::number(number);
    replace(block, line.numberStart(), line.numberLength, digits);
    return int(digits.size()) - line.numberLength;
}

// Makes the numbered items after `block` count on from it. `before` is the number the
// preceding item had before this edit: past a blank line, only an item that followed on
// from it still belongs to the list. `shift` moves the lines nested under `block`.
void renumberAfter(const QTextBlock &block, qint64 before, int shift = 0)
{
    const Line first = parse(block.text());
    qint64 number = first.number;
    bool afterBlank = false;
    FenceTracker fence;
    for (QTextBlock b = block.next(); b.isValid(); b = b.next()) {
        const Line line = parse(b.text());
        const bool fenced = fence.feed(b.text());
        if (line.blank) {
            afterBlank = true;
            continue;
        }
        if (line.indent > first.indent) {
            if (shift != 0)
                setIndent(b, line, line.indent + shift);
            continue;
        }
        if (fenced || !first.sameList(line) || (afterBlank && line.number != before + 1))
            return;
        before = line.number;
        shift = setNumber(b, line, ++number);
        afterBlank = false;
    }
}

struct Found {
    QTextBlock block;
    Line line;
};

// The nearest item above at `indent` or less, looking past deeper lines and blanks.
std::optional<Found> itemAbove(const QTextBlock &block, int indent, const QString &quote)
{
    for (QTextBlock b = block.previous(); b.isValid(); b = b.previous()) {
        const Line line = parse(b.text());
        if (line.quote.trimmed() != quote.trimmed())
            return std::nullopt;
        if (line.blank || line.indent > indent)
            continue;
        if (!line.isItem() || insideFence(b))
            return std::nullopt;
        return Found{b, line};
    }
    return std::nullopt;
}

// Items left behind under a different parent start counting from one again.
void restartChildren(const QTextBlock &parent, int indent)
{
    const QTextBlock child = parent.next();
    if (!child.isValid())
        return;
    const Line line = parse(child.text());
    if (!line.isNumbered() || line.indent != indent || indent <= parse(parent.text()).indent)
        return;
    const int shift = setNumber(child, line, 1);
    renumberAfter(child, line.number, shift);
}

// The last line nested under an item.
QTextBlock subtreeEnd(const QTextBlock &item, int indent)
{
    QTextBlock last = item;
    for (QTextBlock b = item.next(); b.isValid(); b = b.next()) {
        const Line line = parse(b.text());
        if (line.blank)
            continue;
        if (line.indent <= indent)
            break;
        last = b;
    }
    return last;
}

// Moves an item and everything under it, then fixes the numbers around it.
// Returns the last line that belongs to it.
QTextBlock moveItem(const QTextBlock &item, bool deeper)
{
    const Line line = parse(item.text());
    const QTextBlock last = subtreeEnd(item, line.indent);
    const auto above = itemAbove(item, deeper ? line.indent : line.indent - 1, line.quote);
    int target = 0;
    if (deeper) {
        if (!above || above->line.contentIndent <= line.indent)
            return last; // nothing to nest under
        target = above->line.contentIndent;
    } else {
        if (line.indent == 0)
            return last;
        target = above ? above->line.indent : 0;
    }

    int widened = 0;
    qint64 siblingNumber = line.number;
    if (line.isNumbered()) {
        const auto sibling = itemAbove(item, target, line.quote);
        const bool follows = sibling && sibling->line.isNumbered() && sibling->line.indent == target
            && sibling->line.delimiter == line.delimiter;
        siblingNumber = follows ? sibling->line.number : 0;
        widened = setNumber(item, line, siblingNumber + 1);
    }
    for (QTextBlock b = item;; b = b.next()) {
        const Line current = parse(b.text());
        if (!current.blank)
            setIndent(b, current, current.indent + target - line.indent + (b == item ? 0 : widened));
        if (b == last)
            break;
    }

    if (line.isNumbered())
        renumberAfter(item, siblingNumber);
    if (deeper) {
        if (above->line.indent == line.indent && above->line.isNumbered())
            renumberAfter(above->block, line.number);
    } else if (last == item) {
        restartChildren(item, line.indent);
    }
    return last;
}

bool moveItems(QTextCursor &cursor, bool deeper)
{
    QTextDocument *doc = cursor.document();
    if (!doc)
        return false;
    const QTextBlock first = doc->findBlock(cursor.selectionStart());
    QTextBlock last = doc->findBlock(cursor.selectionEnd());
    // A selection ending at the very start of a line does not include that line.
    if (last != first && cursor.selectionEnd() == last.position())
        last = last.previous();

    QList<QTextBlock> items;
    for (QTextBlock b = first; b.isValid(); b = b.next()) {
        if (insideFence(b))
            return false;
        if (parse(b.text()).isItem())
            items.append(b);
        if (b == last)
            break;
    }
    if (items.isEmpty())
        return false;

    QTextCursor edit(doc);
    edit.beginEditBlock();
    int done = -1;
    for (const QTextBlock &item : std::as_const(items)) {
        if (item.blockNumber() > done) // otherwise it moved along with its parent
            done = moveItem(item, deeper).blockNumber();
    }
    edit.endEditBlock();
    return true;
}

// Return on an item or quote with nothing in it.
void endOrOutdent(QTextCursor &cursor, const QTextBlock &block, const Line &line)
{
    if (!line.isItem()) {
        // Drop the innermost quote mark.
        const auto mark = line.quote.lastIndexOf(u'>');
        QString outer = line.quote.first(mark);
        if (outer.trimmed().isEmpty())
            outer.clear();
        replace(block, 0, int(block.text().size()), outer);
    } else {
        const auto parent = line.indent > 0 ? itemAbove(block, line.indent - 1, line.quote) : std::nullopt;
        if (parent) {
            // Become the parent's next sibling, with the parent's kind of marker.
            const Line &p = parent->line;
            replace(block, 0, int(block.text().size()),
                    line.quote + QString(p.indent, u' ') + p.marker(p.number + 1));
            if (p.isNumbered())
                renumberAfter(block, p.number);
            restartChildren(block, line.indent);
        } else {
            replace(block, 0, int(block.text().size()), line.quote);
        }
    }
    cursor.setPosition(block.position() + block.length() - 1);
}

}

bool handleReturn(QTextCursor &cursor)
{
    QTextDocument *doc = cursor.document();
    if (!doc)
        return false;
    const int start = cursor.selectionStart();
    const QTextBlock block = doc->findBlock(start);
    const Line line = parse(block.text());
    if ((!line.isItem() && line.quote.isEmpty()) || start - block.position() < line.prefixLength
        || insideFence(block) || insideFence(doc->findBlock(cursor.selectionEnd())))
        return false;

    cursor.beginEditBlock();
    if (line.empty && !cursor.hasSelection()) {
        endOrOutdent(cursor, block, line);
    } else {
        cursor.removeSelectedText();
        // "one | two" becomes "one" and "two", without a stray space before "two".
        const QString text = cursor.block().text();
        int spaces = 0;
        while (cursor.positionInBlock() + spaces < text.size()
               && (text[cursor.positionInBlock() + spaces] == u' ' || text[cursor.positionInBlock() + spaces] == u'\t'))
            ++spaces;
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, spaces);
        cursor.removeSelectedText();

        cursor.insertBlock();
        QString prefix = line.quote;
        if (line.isItem())
            prefix += block.text().mid(line.quote.size(), line.indentLength) + line.marker(line.number + 1);
        cursor.insertText(prefix);
        if (line.isNumbered()) {
            const int widened = int(QString::number(line.number + 1).size()) - line.numberLength;
            const int caret = cursor.position();
            renumberAfter(cursor.block(), line.number, widened);
            cursor.setPosition(caret);
        }
    }
    cursor.endEditBlock();
    return true;
}

bool handleIndent(QTextCursor &cursor)
{
    return moveItems(cursor, true);
}

bool handleOutdent(QTextCursor &cursor)
{
    return moveItems(cursor, false);
}

std::optional<TaskBox> taskInLine(const QString &line)
{
    if (!line.contains(u'[')) // most lines
        return std::nullopt;
    const Line parsed = parse(line);
    if (!parsed.checkbox)
        return std::nullopt;
    return TaskBox{parsed.boxStart, line[parsed.boxStart + 1] != u' '};
}

bool toggleTask(QTextDocument *document, int position)
{
    const QTextBlock block = document->findBlock(position);
    if (!block.isValid() || insideFence(block))
        return false;
    const auto box = taskInLine(block.text());
    if (!box || block.position() + box->start != position)
        return false;
    // The new one goes in behind the old one, so that a caret on either side stays there.
    QTextCursor edit(document);
    edit.beginEditBlock();
    edit.setPosition(position + 2);
    edit.insertText(box->ticked ? QStringLiteral(" ") : QStringLiteral("x"));
    edit.setPosition(position + 1);
    edit.deleteChar();
    edit.endEditBlock();
    return true;
}

bool handleTick(QTextCursor &cursor)
{
    const QTextBlock block = cursor.block();
    if (!block.isValid() || insideFence(block))
        return false;
    const QString text = block.text();
    if (const auto box = taskInLine(text))
        return toggleTask(cursor.document(), block.position() + box->start);
    static const QRegularExpression headingOrRule(QStringLiteral(R"(^\s*(#{1,6}(\s|$)|([-*_])(\s*\3){2,}\s*$))"));
    const Line line = parse(text);
    if (headingOrRule.matchView(text).hasMatch() || (!line.isItem() && !line.quote.isEmpty()))
        return false;
    if (line.isItem())
        replace(block, line.prefixLength, 0, QStringLiteral("[ ] "));
    else
        replace(block, line.indentLength, 0, QStringLiteral("- [ ] "));
    return true;
}

}
