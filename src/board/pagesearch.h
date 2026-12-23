#pragma once
#include "journal/journalsearch.h"

#include <QDateTime>

namespace scrapbook {

struct PageHit {
    QString id;
    QString name;
    QDateTime modified;
    // In the notes if possible, else in text on the drawing (position -1), else the name
    // (matchLength 0, and the snippet is how the notes begin).
    Snippet match;
};

// Finds pages whose name, notes and drawn text together hold every word of `query`,
// ignoring case, last changed first. Safe to call from any thread.
QList<PageHit> searchPages(const QString &folder, const QString &query, int limit = 200,
                           std::stop_token stop = {});

}
