#include "board/pagesearch.h"

#include "board/boardstore.h"
#include "board/pagetitle.h"

#include <QFileInfo>
#include <QHash>
#include <QMutex>

#include <algorithm>

namespace scrapbook {
namespace {

struct Words {
    QDateTime modified;
    qint64 size = -1;
    QString notes;
    QString drawn; // each text on the drawing on lines of its own
};
// What was read before, by path, so that searching as you type does not read it all again.
QMutex readLock;
QHash<QString, Words> readBefore;

Words wordsOf(const BoardStore &store, const QString &id)
{
    const QString path = store.folder().entries + u'/' + id + QStringLiteral(".json");
    const QFileInfo file(path);
    {
        const QMutexLocker lock(&readLock);
        const auto it = readBefore.constFind(path);
        if (it != readBefore.cend() && it->modified == file.lastModified() && it->size == file.size())
            return *it;
    }
    Words words{file.lastModified(), file.size(), {}, {}};
    const auto loaded = store.load(id);
    words.notes = loaded.board.notes;
    for (const Element &e : loaded.board.elements) {
        if (e.type == Element::Text)
            words.drawn += e.text + u'\n';
    }
    const QMutexLocker lock(&readLock);
    readBefore.insert(path, words);
    return words;
}

}

QList<PageHit> searchPages(const QString &folder, const QString &query, int limit, std::stop_token stop)
{
    const QStringList words = query.simplified().split(u' ', Qt::SkipEmptyParts);
    QList<PageHit> hits;
    if (words.isEmpty())
        return hits;
    const BoardStore store({folder, {}, false});
    for (const BoardStore::Info &page : store.list()) {
        if (stop.stop_requested() || hits.size() >= limit)
            break;
        if (!page.readable)
            continue;
        const Words found = wordsOf(store, page.id);
        const auto has = [&](const QString &text, const QString &word) { return text.contains(word, Qt::CaseInsensitive); };
        if (!std::ranges::all_of(words, [&](const QString &w) {
                return has(page.name, w) || has(found.notes, w) || has(found.drawn, w);
            }))
            continue;
        PageHit hit{page.id, page.name, page.modified, {}};
        // The name is shown anyway, so look below the title.
        const qsizetype body = titleOf(found.notes) == page.name ? std::max<qsizetype>(0, found.notes.indexOf(u'\n')) : 0;
        const auto show = [&](const QString &text, qsizetype from) {
            for (const QString &word : words) {
                if (const qsizetype at = text.indexOf(word, from, Qt::CaseInsensitive); at >= 0) {
                    hit.match = snippetAround(text, at, word.size());
                    return true;
                }
            }
            return false;
        };
        const bool onlyTitle = body == 0 && titleOf(found.notes) == page.name && !page.name.isEmpty();
        if (onlyTitle || !show(found.notes, body)) {
            if (!show(found.drawn, 0))
                hit.match.snippet = page.beginning;
            hit.match.position = -1;
        }
        hits.append(hit);
    }
    return hits;
}

}
