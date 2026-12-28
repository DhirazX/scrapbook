#include "journal/markdownhighlighter.h"

#include "journal/linktext.h"
#include "journal/listediting.h"

#include <QFontMetricsF>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

#include <array>

namespace scrapbook {

MarkdownHighlighter::MarkdownHighlighter(QObject *parent) : QSyntaxHighlighter(parent) {}

void MarkdownHighlighter::setColors(const QColor &faint, const QColor &accent)
{
    if (m_faint == faint && m_accent == accent)
        return;
    m_faint = faint;
    m_accent = accent;
    if (document())
        rehighlight();
}

void MarkdownHighlighter::setBaseSize(int pixels)
{
    if (pixels == m_baseSize)
        return;
    m_baseSize = pixels;
    if (document())
        rehighlight();
}

void MarkdownHighlighter::rehighlightLinks()
{
    if (!document())
        return;
    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
        if (block.text().contains(QLatin1String("[[")))
            rehighlightBlock(block);
    }
}

void MarkdownHighlighter::rehighlightTasks()
{
    if (!document())
        return;
    for (QTextBlock block = document()->begin(); block.isValid(); block = block.next()) {
        if (block.userState() != InsideFence && taskInLine(block.text()))
            rehighlightBlock(block);
    }
}

// Adds to the formatting already on a range, so bold inside a heading keeps its size.
void MarkdownHighlighter::merge(qsizetype start, qsizetype length, const QTextCharFormat &extra)
{
    for (qsizetype i = start; i < start + length; ++i) {
        QTextCharFormat f = format(int(i));
        f.merge(extra);
        setFormat(int(i), 1, f);
    }
}

void MarkdownHighlighter::highlightBlock(const QString &text)
{
    // Keep these two in step with FenceTracker in listediting.cpp.
    static const QRegularExpression fenceOpen(QStringLiteral(R"(^\s*```[^`]*$)"));
    static const QRegularExpression fenceClose(QStringLiteral(R"(^\s*```+\s*$)"));
    static const QRegularExpression rule(QStringLiteral(R"(^\s*([-*_])(\s*\1){2,}\s*$)"));
    static const QRegularExpression heading(QStringLiteral(R"(^(#{1,6})\s+)"));
    static const QRegularExpression quote(QStringLiteral(R"(^\s*>\s?)"));
    static const QRegularExpression list(QStringLiteral(R"(^\s*([-*+]|\d+[.)])\s+(\[[ xX]\](?:\s+|$))?)"));

    QTextCharFormat dim;
    dim.setForeground(m_faint);
    dim.setProperty(MarkerProperty, true);
    QTextCharFormat code;
    code.setFontFamilies({QStringLiteral("monospace")});
    code.setProperty(QTextFormat::FontPixelSize, scaled(18));

    const bool wasFenced = previousBlockState() == InsideFence;
    if ((wasFenced ? fenceClose : fenceOpen).matchView(text).hasMatch()) {
        merge(0, text.size(), dim);
        setCurrentBlockState(wasFenced ? NormalBlock : InsideFence);
        return;
    }
    setCurrentBlockState(wasFenced ? InsideFence : NormalBlock);
    if (wasFenced) {
        merge(0, text.size(), code);
        return;
    }

    if (rule.matchView(text).hasMatch()) {
        merge(0, text.size(), dim);
        return;
    }
    if (const auto m = heading.matchView(text); m.hasMatch()) {
        static constexpr std::array sizes{32, 28, 25, 23, 22, 22};
        QTextCharFormat head;
        head.setProperty(QTextFormat::FontPixelSize, scaled(sizes[size_t(m.capturedLength(1) - 1)]));
        head.setFontWeight(QFont::Bold);
        merge(0, text.size(), head);
        merge(0, m.capturedLength(0), dim);
        highlightInline(text, m.capturedLength(0));
        return;
    }
    if (const auto m = quote.matchView(text); m.hasMatch()) {
        QTextCharFormat quoted;
        quoted.setForeground(m_faint.lightness() < 128 ? m_faint.lighter(160) : m_faint.darker(135));
        quoted.setFontItalic(true);
        merge(0, text.size(), quoted);
        merge(0, m.capturedLength(0), dim);
        highlightTask(text);
        highlightInline(text, m.capturedLength(0));
        return;
    }
    if (const auto m = list.matchView(text); m.hasMatch()) {
        QTextCharFormat marker;
        marker.setForeground(m_accent);
        merge(0, m.capturedLength(0), marker);
        highlightTask(text);
        highlightInline(text, m.capturedLength(0));
        return;
    }
    highlightInline(text, 0);
}

void MarkdownHighlighter::highlightTask(const QString &text)
{
    const auto task = taskInLine(text);
    if (!task)
        return;
    const int end = task->start + TaskBox::length;
    if (task->ticked) {
        QTextCharFormat done;
        done.setForeground(m_faint);
        done.setFontStrikeOut(true);
        int from = end;
        while (from < text.size() && text[from].isSpace())
            ++from;
        merge(from, text.size() - from, done);
    }
    QFont font = document()->defaultFont();
    font.setPixelSize(m_baseSize);
    const qreal natural = QFontMetricsF(font).horizontalAdvance(text.sliced(task->start, TaskBox::length));
    QTextCharFormat hidden;
    hidden.setForeground(QColor(Qt::transparent));
    hidden.setFontItalic(false);
    hidden.setFontLetterSpacingType(QFont::AbsoluteSpacing);
    hidden.setFontLetterSpacing((taskWidth() - natural) / TaskBox::length);
    merge(task->start, TaskBox::length, hidden);
}

void MarkdownHighlighter::highlightInline(const QString &source, qsizetype from)
{
    // Code spans go first and are blanked out, so markers inside them are ignored.
    static const QRegularExpression code(QStringLiteral(R"((`+)(.+?)\1)"));
    static const QRegularExpression link(QStringLiteral(R"((\[)([^\]]+)(\]\([^)\s]+\)))"));
    static const QRegularExpression bold(QStringLiteral(R"((\*\*|__)(?=\S)(.+?)(?<=\S)\1)"));
    static const QRegularExpression strike(QStringLiteral(R"((~~)(?=\S)(.+?)(?<=\S)\1)"));
    static const QRegularExpression italic(
        QStringLiteral(R"((?<![*\w])([*_])(?=[^\s*_])(.+?)(?<=[^\s*_])\1(?![*\w]))"));

    QString text = source;
    QTextCharFormat dim;
    dim.setForeground(m_faint);
    dim.setProperty(MarkerProperty, true);

    const auto apply = [&](const QRegularExpression &re, const QTextCharFormat &style, bool blankAll) {
        QList<std::pair<qsizetype, qsizetype>> blanks;
        for (auto it = re.globalMatch(text, from); it.hasNext();) {
            const auto m = it.next();
            const qsizetype open = m.capturedStart(2) - m.capturedStart(0);
            const qsizetype close = m.capturedEnd(0) - m.capturedEnd(2);
            merge(m.capturedStart(2), m.capturedLength(2), style);
            merge(m.capturedStart(0), open, dim);
            merge(m.capturedEnd(2), close, dim);
            if (blankAll) {
                blanks.append({m.capturedStart(0), m.capturedLength(0)});
            } else {
                blanks.append({m.capturedStart(0), open});
                blanks.append({m.capturedEnd(2), close});
            }
        }
        // A letter, not a space, so surrounding markers still count as touching text.
        for (const auto &[start, length] : std::as_const(blanks))
            text.replace(start, length, QString(length, u'\u00b7'));
    };

    QTextCharFormat codeStyle;
    codeStyle.setFontFamilies({QStringLiteral("monospace")});
    codeStyle.setProperty(QTextFormat::FontPixelSize, scaled(18));
    codeStyle.setForeground(m_accent);
    apply(code, codeStyle, true);

    if (m_linkExists) {
        for (const LinkSpan &span : linksInLine(text)) {
            if (span.outerStart() < from)
                continue;
            const bool exists = m_linkExists(span.text);
            QColor colour = m_accent;
            if (!exists)
                colour.setAlphaF(0.6f);
            QTextCharFormat page;
            page.setForeground(colour);
            page.setFontUnderline(exists);
            merge(span.start, span.length, page);
            merge(span.outerStart(), 2, dim);
            merge(span.start + span.length, 2, dim);
            // Signs in a page's name are part of the name.
            const qsizetype length = span.outerEnd() - span.outerStart();
            text.replace(span.outerStart(), length, QString(length, u'\u00b7'));
        }
    }

    QTextCharFormat linkStyle;
    linkStyle.setForeground(m_accent);
    linkStyle.setFontUnderline(true);
    apply(link, linkStyle, false);

    QTextCharFormat boldStyle;
    boldStyle.setFontWeight(QFont::Bold);
    apply(bold, boldStyle, false);

    QTextCharFormat strikeStyle;
    strikeStyle.setFontStrikeOut(true);
    apply(strike, strikeStyle, false);

    QTextCharFormat italicStyle;
    italicStyle.setFontItalic(true);
    apply(italic, italicStyle, false);
}

}
