#pragma once
#include <QColor>
#include <QFont>
#include <QList>
#include <QString>
#include <QTextLayout>

#include <memory>
#include <vector>

class QPainter;

// Notes outside the app: the Markdown signs are gone and what they mean is shown.
// Every line stays a line of its own, as in the app. Safe on any thread.
namespace scrapbook {

struct WritingLook {
    QString family;
    int size = 22; // of ordinary letters
    QColor ink, faint, accent;
};

struct WrittenLine {
    enum Kind { Words, Rule };
    Kind kind = Words;
    int indent = 0;     // in letters, of a list item
    QString marker;     // "•" or "2."
    int task = -1;      // 0 open, 1 done
    bool quote = false;
    bool heading = false;
    QString text;
    QList<QTextLayout::FormatRange> formats;
};
// Without empty lines at either end.
QList<WrittenLine> writtenLines(const QString &markdown, const WritingLook &look);

QString plainText(const QString &markdown);

// Laid out in rows of one height, like on ruled paper.
class Writing
{
public:
    Writing(const QString &markdown, const WritingLook &look, double width, double rowHeight);
    ~Writing();
    int rows() const { return int(m_rows.size()); }
    // The first row of each page when `most` fit on one; no heading ends a page.
    QList<int> pages(int most) const;
    // Rows from..to, the first with its top at the origin.
    void paint(QPainter &painter, int from, int to) const;

private:
    struct Item {
        WrittenLine line;
        double left = 0;
        std::unique_ptr<QTextLayout> layout;
    };
    struct Row {
        int item;
        int line; // of its layout
    };
    WritingLook m_look;
    double m_width, m_rowHeight;
    std::vector<Item> m_items;
    std::vector<Row> m_rows;
};

}
