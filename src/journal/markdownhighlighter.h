#pragma once
#include <QColor>
#include <QSyntaxHighlighter>

#include <functional>

namespace scrapbook {

// Set on characters that only say how the text should look, such as ** and #.
constexpr int MarkerProperty = 0x100000 + 71; // QTextFormat::UserProperty and up

// Block state used by the highlighter and by list editing to spot code blocks.
enum MarkdownBlockState { NormalBlock = 0, InsideFence = 1 };

// Styles Markdown in place. The text itself is never changed.
class MarkdownHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
public:
    explicit MarkdownHighlighter(QObject *parent = nullptr);
    void setColors(const QColor &faint, const QColor &accent);
    // Size of ordinary text in pixels; headings and code are scaled from it.
    void setBaseSize(int pixels);
    // Styles [[links]] too, fainter where `exists` says there is no such page.
    void setLinks(std::function<bool(const QString &)> exists) { m_linkExists = std::move(exists); }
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

    int scaled(int pixels) const { return qRound(pixels * m_baseSize / 22.0); }

    std::function<bool(const QString &)> m_linkExists;
    int m_baseSize = 22;
    QColor m_faint = Qt::gray;
    QColor m_accent = Qt::red;
};

}
