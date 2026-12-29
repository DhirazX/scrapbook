#pragma once
#include <QColor>
#include <QSyntaxHighlighter>

#include <functional>

namespace scrapbook {

// Set on characters that only say how the text should look, such as ** and #.
constexpr int MarkerProperty = 0x100000 + 71; // QTextFormat::UserProperty and up

// Block state used by the highlighter and by list editing to spot code blocks.
enum MarkdownBlockState { NormalBlock = 0, InsideFence = 1 };

// What is drawn in place of the signs that a line begins with, or consists of.
enum class LineSign { None, Bullet, Quote, Rule };
struct SignSpan {
    LineSign sign = LineSign::None;
    int start = 0; // in the line
    int length = 0;
};
// None for lines in code, which the caller has to know about.
SignSpan signInLine(const QString &text);

// Styles Markdown in place. The text itself is never changed.
class MarkdownHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    explicit MarkdownHighlighter(QObject *parent = nullptr);
    void setColors(const QColor &faint, const QColor &accent);
    // Size of ordinary text in pixels; headings and code are scaled from it.
    void setBaseSize(int pixels);
    void setPlain(bool plain); // leaves everything as it is written
    // Shows the text as it is meant: signs such as ** and # take no room, except those around
    // the caret. Whoever shows the text draws bullets, the bars of quotes and rules.
    void setLive(bool live) { m_live = live; }
    void setCaret(int position); // -1 for none; touches only lines that now look different
    // Styles [[links]] too, fainter where `exists` says there is no such page.
    void setLinks(std::function<bool(const QString &)> exists) { m_linkExists = std::move(exists); }
    bool showsSigns(int lineStart) const;
    void rehighlightLinks(); // only the lines that have any
    // The brackets of a task are not seen, because a box is drawn over them, but keep this
    // much room in every font and ticked or not.
    int taskWidth() const { return scaled(24); }
    void rehighlightTasks(); // after the font has changed

protected:
    void highlightBlock(const QString &text) override;

private:
    void merge(qsizetype start, qsizetype length, const QTextCharFormat &extra);
    void highlightTask(const QString &text);
    void highlightInline(const QString &text, qsizetype from);

    struct Shown;  // in the user data of each line: its signs, and whether they show
    bool touched(qsizetype start, qsizetype end) const;
    // Signs of something that reaches from `start` to `end`, which bring them out when touched.
    void sign(qsizetype start, qsizetype end, qsizetype from, qsizetype length);
    void applyHidden(const QString &text);
    void styleBlock(const QString &text);

    int scaled(int pixels) const { return qRound(pixels * m_baseSize / 22.0); }

    std::function<bool(const QString &)> m_linkExists;
    int m_baseSize = 22;
    bool m_plain = false;
    bool m_live = false;
    int m_caret = -1;
    struct Span { qsizetype start, end; bool shown; };
    QList<Span> m_spans; // of the line being styled
    QList<std::pair<qsizetype, qsizetype>> m_hidden;
    QColor m_faint = Qt::gray;
    QColor m_accent = Qt::red;
};

}
