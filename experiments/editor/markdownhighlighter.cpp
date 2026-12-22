#include "markdownhighlighter.h"

#include <QRegularExpression>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>

#include <array>

namespace {
enum BlockState { Normal = 0, InFence = 1 };
}

MarkdownHighlighter::MarkdownHighlighter(QObject *parent) : QSyntaxHighlighter(parent) {}

void MarkdownHighlighter::setTarget(QQuickTextDocument *target)
{
    if (m_target == target)
        return;
    m_target = target;
    setDocument(target ? target->textDocument() : nullptr);
    emit targetChanged();
}

void MarkdownHighlighter::load(const QString &markdown)
{
    QTextDocument *doc = document();
    if (!doc || !m_target->parent())
        return;
    doc->setUndoRedoEnabled(false);
    // Load through the TextEdit, not doc->setPlainText(): only then does Qt notice
    // long text and draw just the visible part (1.4 ms instead of 28 ms per key).
    m_target->parent()->setProperty("text", markdown);
    QTextBlockFormat block;
    block.setLineHeight(m_lineHeight, QTextBlockFormat::FixedHeight);
    QTextCursor cursor(doc);
    cursor.select(QTextCursor::Document);
    cursor.mergeBlockFormat(block);
    doc->setUndoRedoEnabled(true);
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
    static const QRegularExpression fence(QStringLiteral(R"(^\s*```)"));
    static const QRegularExpression heading(QStringLiteral(R"(^(#{1,6})\s+)"));
    static const QRegularExpression quote(QStringLiteral(R"(^\s*>\s?)"));
    static const QRegularExpression list(QStringLiteral(R"(^\s*([-*+]|\d+[.)])\s+(\[[ xX]\]\s+)?)"));

    QTextCharFormat dim;
    dim.setForeground(m_faint);
    QTextCharFormat code;
    code.setFontFamilies({QStringLiteral("monospace")});
    code.setProperty(QTextFormat::FontPixelSize, 18);

    const bool wasFenced = previousBlockState() == InFence;
    if (fence.matchView(text).hasMatch()) {
        merge(0, text.size(), dim);
        setCurrentBlockState(wasFenced ? Normal : InFence);
        return;
    }
    setCurrentBlockState(wasFenced ? InFence : Normal);
    if (wasFenced) {
        merge(0, text.size(), code);
        return;
    }

    if (const auto m = heading.matchView(text); m.hasMatch()) {
        static constexpr std::array sizes{32, 28, 25, 23, 22, 22};
        QTextCharFormat head;
        head.setProperty(QTextFormat::FontPixelSize, sizes[size_t(m.capturedLength(1) - 1)]);
        head.setFontWeight(QFont::Bold);
        merge(0, text.size(), head);
        merge(0, m.capturedLength(0), dim);
        highlightInline(text, m.capturedLength(0));
        return;
    }
    if (const auto m = quote.matchView(text); m.hasMatch()) {
        QTextCharFormat quoted;
        quoted.setForeground(m_faint.darker(135));
        quoted.setFontItalic(true);
        merge(0, text.size(), quoted);
        merge(0, m.capturedLength(0), dim);
        highlightInline(text, m.capturedLength(0));
        return;
    }
    if (const auto m = list.matchView(text); m.hasMatch()) {
        QTextCharFormat marker;
        marker.setForeground(m_accent);
        merge(0, m.capturedLength(0), marker);
        const QString box = m.captured(2);
        if (box.contains(u'x', Qt::CaseInsensitive)) {
            QTextCharFormat done;
            done.setForeground(m_faint);
            done.setFontStrikeOut(true);
            merge(m.capturedLength(0), text.size() - m.capturedLength(0), done);
        }
        highlightInline(text, m.capturedLength(0));
        return;
    }
    highlightInline(text, 0);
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
    codeStyle.setProperty(QTextFormat::FontPixelSize, 18);
    codeStyle.setForeground(m_accent);
    apply(code, codeStyle, true);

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
