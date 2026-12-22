#include "journal/journalsearch.h"

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTextBoundaryFinder>

#include <algorithm>

namespace scrapbook {
namespace {

constexpr qsizetype kContextBefore = 40;
constexpr qsizetype kContextAfter = 90;

struct Day {
    QDate date;
    QString path;
};

QList<Day> daysNewestFirst(const QString &root)
{
    const QDir journal(QDir(root).filePath(QStringLiteral("journal")));
    const QString format = QStringLiteral("yyyy-MM-dd");
    QList<Day> days;
    for (const QString &name : journal.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDate date = QDate::fromString(name, format);
        if (date.isValid() && date.toString(format) == name)
            days.append({date, journal.filePath(name + QStringLiteral("/entry.md"))});
    }
    std::ranges::sort(days, std::ranges::greater{}, &Day::date);
    return days;
}

// The text as the editor would hold it, so positions line up. Null if unreadable.
QString readEntry(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray bytes = file.readAll();
    // Damaged entries cannot be opened in the editor either.
    if (file.error() != QFileDevice::NoError || !QUtf8StringView(bytes).isValidUtf8())
        return {};
    QString text = QString::fromUtf8(bytes);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    return text;
}

bool isLineBreak(QChar c)
{
    return c == u'\n' || c == u'\r' || c == QChar::ParagraphSeparator || c == QChar::LineSeparator;
}

void fillSnippet(SearchHit &hit, const QString &text, qsizetype length)
{
    qsizetype start = hit.position;
    qsizetype end = hit.position + length;
    while (start > 0 && !isLineBreak(text[start - 1]))
        --start;
    while (end < text.size() && !isLineBreak(text[end]))
        ++end;
    while (start < hit.position && text[start].isSpace())
        ++start;
    while (end > hit.position + length && text[end - 1].isSpace())
        --end;

    const QString line = text.mid(start, end - start);
    const qsizetype match = hit.position - start;
    const qsizetype matchEnd = match + length;
    QTextBoundaryFinder characters(QTextBoundaryFinder::Grapheme, line);

    // Cut at a space if there is one nearby, else between whole characters.
    qsizetype from = 0;
    if (match > kContextBefore) {
        from = match - kContextBefore;
        qsizetype space = from;
        while (space < match && !line[space].isSpace())
            ++space;
        if (space < match) {
            from = space + 1;
        } else {
            characters.setPosition(from);
            if (!characters.isAtBoundary())
                from = std::max<qsizetype>(0, characters.toPreviousBoundary());
        }
    }
    qsizetype to = line.size();
    if (to - matchEnd > kContextAfter) {
        to = matchEnd + kContextAfter;
        qsizetype space = to;
        while (space > matchEnd && !line[space].isSpace())
            --space;
        if (space > matchEnd) {
            to = space;
        } else {
            characters.setPosition(to);
            if (!characters.isAtBoundary())
                to = std::max<qsizetype>(to, characters.toNextBoundary());
        }
    }

    const QString before = from > 0 ? QStringLiteral("…") : QString();
    hit.snippet = before + line.mid(from, to - from);
    hit.snippet.replace(u'\t', u' ');
    if (to < line.size())
        hit.snippet += u'…';
    hit.matchStart = before.size() + match - from;
    hit.matchLength = length;
}

}

QList<SearchHit> searchJournal(const QString &root, const QString &query, int limit,
                               std::stop_token stop)
{
    // simplified() also turns tabs and no-break spaces into plain separators.
    const QStringList words = query.simplified().split(u' ', Qt::SkipEmptyParts);
    QList<SearchHit> hits;
    if (words.isEmpty() || limit <= 0)
        return hits;

    for (const Day &day : daysNewestFirst(root)) {
        if (stop.stop_requested())
            break;
        const QString text = readEntry(day.path);
        const qsizetype position = text.indexOf(words.first(), 0, Qt::CaseInsensitive);
        if (position < 0)
            continue;
        const bool all = std::all_of(words.begin() + 1, words.end(), [&](const QString &word) {
            return text.contains(word, Qt::CaseInsensitive);
        });
        if (!all)
            continue;
        SearchHit hit;
        hit.date = day.date;
        hit.position = position;
        fillSnippet(hit, text, words.first().size());
        hits.append(hit);
        if (hits.size() >= limit)
            break;
    }
    return hits;
}

}
