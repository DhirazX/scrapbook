#pragma once
#include <QDate>
#include <QList>
#include <QString>

#include <stop_token>

namespace scrapbook {

struct Snippet {
    qsizetype position = 0;   // of the match in the whole text, in QChars
    QString snippet;          // one line of context around the match
    qsizetype matchStart = 0; // of the match within snippet
    qsizetype matchLength = 0;
};
Snippet snippetAround(const QString &text, qsizetype position, qsizetype length);

struct SearchHit : Snippet {
    QDate date;
};

// Finds entries containing every word of `query`, ignoring case, newest first,
// one hit per entry (at the first word's first match). Safe to call from any thread.
QList<SearchHit> searchJournal(const QString &entriesFolder, const QString &query, int limit = 200,
                               std::stop_token stop = {});

}
