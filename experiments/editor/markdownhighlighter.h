#pragma once

#include <QColor>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>

// Styles Markdown in place. The text itself is never changed.
class MarkdownHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickTextDocument *target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(QColor faint MEMBER m_faint)
    Q_PROPERTY(QColor accent MEMBER m_accent)
    Q_PROPERTY(int lineHeight MEMBER m_lineHeight)

public:
    explicit MarkdownHighlighter(QObject *parent = nullptr);

    QQuickTextDocument *target() const { return m_target; }
    void setTarget(QQuickTextDocument *target);

    // Replaces the document, giving every line the same height so text sits on
    // ruled paper. Not undoable; undo history starts empty afterwards.
    Q_INVOKABLE void load(const QString &markdown);

signals:
    void targetChanged();

protected:
    void highlightBlock(const QString &text) override;

private:
    void merge(qsizetype start, qsizetype length, const QTextCharFormat &extra);
    void highlightInline(const QString &text, qsizetype from);

    QQuickTextDocument *m_target = nullptr;
    QColor m_faint = Qt::gray;
    QColor m_accent = Qt::red;
    int m_lineHeight = 38;
};
