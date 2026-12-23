#pragma once
#include <QColor>
#include <QSyntaxHighlighter>

#include <functional>

namespace scrapbook {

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

protected:
    void highlightBlock(const QString &text) override;

private:
    void merge(qsizetype start, qsizetype length, const QTextCharFormat &extra);
    void highlightInline(const QString &text, qsizetype from);

    int scaled(int pixels) const { return qRound(pixels * m_baseSize / 22.0); }

    std::function<bool(const QString &)> m_linkExists;
    int m_baseSize = 22;
    QColor m_faint = Qt::gray;
    QColor m_accent = Qt::red;
};

}
