#include "export/writing.h"

#include "journal/listediting.h"
#include "journal/markdownhighlighter.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextOption>

#include <algorithm>

namespace scrapbook {
namespace {

QFont fontOf(const WritingLook &look)
{
    QFont font(look.family);
    font.setPixelSize(look.size);
    return font;
}

// Copies `block` from `from` on, without the signs.
void copyWords(const QTextBlock &block, qsizetype from, const WritingLook &look, WrittenLine &out)
{
    const QString text = block.text();
    const QList<QTextLayout::FormatRange> ranges = block.layout()->formats();
    std::vector<int> formatAt(size_t(text.size()), -1);
    for (int r = 0; r < ranges.size(); ++r)
        for (int i = std::max(0, ranges[r].start); i < std::min(int(text.size()), ranges[r].start + ranges[r].length); ++i)
            formatAt[size_t(i)] = r;

    const auto append = [&](const QString &words, const QTextCharFormat &format) {
        if (format.propertyCount() > 0)
            out.formats.append({int(out.text.size()), int(words.size()), format});
        out.text += words;
    };
    for (qsizetype i = from; i < text.size();) {
        const int r = formatAt[size_t(i)];
        qsizetype end = i + 1;
        while (end < text.size() && formatAt[size_t(end)] == r)
            ++end;
        const QTextCharFormat format = r < 0 ? QTextCharFormat() : ranges[r].format;
        const QString part = text.sliced(i, end - i);
        if (!format.hasProperty(MarkerProperty)) {
            append(part, format);
        } else if (const qsizetype to = part.indexOf(QLatin1String("](")); to >= 0) {
            // On paper nobody can click to see where a link goes. Other signs may touch these.
            QTextCharFormat quiet;
            quiet.setForeground(look.faint);
            append(u" (" + part.sliced(to + 2, part.indexOf(u')', to) - to - 2) + u')', quiet);
        }
        i = end;
    }
}

}

QList<WrittenLine> writtenLines(const QString &markdown, const WritingLook &look)
{
    static const QRegularExpression quote(QStringLiteral(R"(^\s*>\s?)"));
    static const QRegularExpression heading(QStringLiteral(R"(^#{1,6}\s+)"));
    static const QRegularExpression list(QStringLiteral(R"(^(\s*)([-*+]|\d+[.)])\s+)"));

    QTextDocument doc;
    doc.setUndoRedoEnabled(false);
    doc.setDefaultFont(fontOf(look));
    doc.setPlainText(markdown);
    MarkdownHighlighter highlighter;
    highlighter.setColors(look.faint, look.accent);
    highlighter.setBaseSize(look.size);
    highlighter.setLinks([](const QString &) { return true; });
    highlighter.setDocument(&doc);
    highlighter.rehighlight();

    QList<WrittenLine> lines;
    FenceTracker fences;
    bool fenced = false;
    for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
        const QString text = block.text();
        const bool wasFenced = std::exchange(fenced, block.userState() == InsideFence);
        WrittenLine line;
        if (fences.feed(text)) {
            if (!wasFenced || !fenced)
                continue; // the ``` lines
            copyWords(block, 0, look, line);
            lines.append(line);
            continue;
        }
        const auto formats = block.layout()->formats();
        const QString trimmed = text.trimmed();
        if (!trimmed.isEmpty() && QStringLiteral("-*_").contains(trimmed[0]) && formats.size() == 1
            && formats[0].length == text.size() && formats[0].format.hasProperty(MarkerProperty)) {
            line.kind = WrittenLine::Rule;
            lines.append(line);
            continue;
        }
        qsizetype from = 0;
        if (const auto m = quote.matchView(text); m.hasMatch()) {
            line.quote = true;
            from = m.capturedEnd(0);
        }
        line.heading = heading.matchView(text).hasMatch();
        if (const auto m = list.match(text.sliced(from)); m.hasMatch()) {
            for (const QChar c : m.captured(1))
                line.indent += c == u'\t' ? 4 : 1;
            line.marker = m.captured(2).size() == 1 ? QStringLiteral("•") : m.captured(2);
            from += m.capturedEnd(0);
            if (const auto task = taskInLine(text)) {
                line.task = task->ticked;
                from = task->start + TaskBox::length;
                while (from < text.size() && text[from].isSpace())
                    ++from;
            }
        }
        copyWords(block, from, look, line);
        lines.append(line);
    }
    const auto blank = [](const WrittenLine &l) {
        return l.kind == WrittenLine::Words && l.marker.isEmpty() && l.text.trimmed().isEmpty();
    };
    while (!lines.isEmpty() && blank(lines.last()))
        lines.removeLast();
    while (!lines.isEmpty() && blank(lines.first()))
        lines.removeFirst();
    return lines;
}

QString plainText(const QString &markdown)
{
    QString out;
    for (const WrittenLine &line : writtenLines(markdown, {})) {
        out += line.quote ? QStringLiteral("    ") : QString();
        if (line.kind == WrittenLine::Rule)
            out += QStringLiteral("----------");
        out += QString(line.indent, u' ');
        if (line.task >= 0)
            out += line.task ? QStringLiteral("[x] ") : QStringLiteral("[ ] ");
        else if (!line.marker.isEmpty())
            out += line.marker + u' ';
        out += line.text + u'\n';
    }
    return out;
}

Writing::Writing(const QString &markdown, const WritingLook &look, double width, double rowHeight)
    : m_look(look), m_width(width), m_rowHeight(rowHeight)
{
    const QFont font = fontOf(look);
    const QFontMetricsF metrics(font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setUseDesignMetrics(true);
    option.setTabStopDistance(metrics.horizontalAdvance(QStringLiteral("    ")));
    for (WrittenLine &line : writtenLines(markdown, look)) {
        Item item;
        item.left = line.quote ? look.size : 0;
        if (!line.marker.isEmpty()) {
            const double room = line.task >= 0 ? look.size * 1.4
                : std::max(look.size * 0.9, metrics.horizontalAdvance(line.marker) + look.size * 0.4);
            // However deep a list goes, half the width stays for its words.
            item.left += std::min(line.indent * look.size * 0.55, width / 2) + room;
        }
        item.layout = std::make_unique<QTextLayout>(line.text, font);
        item.layout->setFormats(line.formats);
        item.layout->setTextOption(option);
        item.layout->setCacheEnabled(true);
        item.layout->beginLayout();
        for (QTextLine l = item.layout->createLine(); l.isValid(); l = item.layout->createLine())
            l.setLineWidth(std::max(width - item.left, 1.0));
        item.layout->endLayout();
        item.line = std::move(line);
        const int count = std::max(1, item.layout->lineCount());
        for (int i = 0; i < count; ++i)
            m_rows.push_back({int(m_items.size()), i});
        m_items.push_back(std::move(item));
    }
}

Writing::~Writing() = default;

QList<int> Writing::pages(int most) const
{
    QList<int> starts;
    for (int at = 0; at < rows();) {
        starts.append(at);
        int end = std::min(at + most, rows());
        // Headings, and the empty lines under them, go along with what they are about.
        if (end < rows()) {
            int back = end;
            const auto empty = [&](int row) { return m_items[size_t(m_rows[size_t(row)].item)].line.text.isEmpty(); };
            const auto heads = [&](int row) { return m_items[size_t(m_rows[size_t(row)].item)].line.heading; };
            while (back > at && empty(back - 1))
                --back;
            const int above = back;
            while (back > at && heads(back - 1))
                --back;
            if (back < above && back > at)
                end = back;
        }
        at = end;
    }
    return starts;
}

void Writing::paint(QPainter &painter, int from, int to) const
{
    painter.save();
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    const double size = m_look.size;
    for (int row = from; row < std::min(to, rows()); ++row) {
        const Item &item = m_items[size_t(m_rows[size_t(row)].item)];
        const int lineNumber = m_rows[size_t(row)].line;
        const double top = (row - from) * m_rowHeight;
        const double baseline = top + m_rowHeight * 0.8; // where Qt puts it in a line of fixed height
        if (item.line.kind == WrittenLine::Rule) {
            painter.setPen(QPen(m_look.faint, 1.4, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(0, top + m_rowHeight * 0.55), QPointF(m_width, top + m_rowHeight * 0.55));
            continue;
        }
        if (item.line.quote) {
            painter.setPen(QPen(m_look.accent, 2.4, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(3, top + m_rowHeight * 0.2), QPointF(3, top + m_rowHeight * 0.95));
        }
        if (lineNumber == 0 && item.line.task >= 0) {
            const double side = size * 0.82;
            const QRectF box(item.left - size * 1.35, baseline - side * 0.88, side, side);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(item.line.task ? m_look.accent : m_look.faint, 1.6));
            painter.drawRoundedRect(box, side * 0.2, side * 0.2);
            if (item.line.task) {
                QPainterPath tick(box.topLeft() + QPointF(side * 0.2, side * 0.5));
                tick.lineTo(box.topLeft() + QPointF(side * 0.44, side * 0.76));
                tick.lineTo(box.topLeft() + QPointF(side * 0.98, side * 0.02));
                painter.setPen(QPen(m_look.accent, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.drawPath(tick);
            }
        } else if (lineNumber == 0 && !item.line.marker.isEmpty()) {
            const QFont font = fontOf(m_look);
            painter.setFont(font);
            painter.setPen(m_look.accent);
            const double wide = QFontMetricsF(font).horizontalAdvance(item.line.marker);
            painter.drawText(QPointF(item.left - wide - size * 0.4, baseline), item.line.marker);
        }
        if (item.line.text.isEmpty())
            continue;
        const QTextLine line = item.layout->lineAt(lineNumber);
        painter.setPen(m_look.ink);
        line.draw(&painter, QPointF(item.left, baseline - line.ascent()) - line.position());
    }
    painter.restore();
}

}
