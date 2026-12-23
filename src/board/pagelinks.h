#pragma once
#include "board/boardstore.h"

#include <QHash>

#include <functional>

// Where [[links]] in notes lead. A link that was picked is tied to the page's id, kept
// beside the notes (Board::links), so that it survives any rename; others go by name.
namespace scrapbook {

// Only the entries whose text is still a link in `notes`.
PageLinks usedLinks(const PageLinks &links, const QString &notes);

// The pages there are, by id and by name.
class PageNames
{
public:
    explicit PageNames(const QList<BoardStore::Info> &pages = {});
    bool has(const QString &id) const { return m_pages.contains(id); }
    // The page a link by name leads to, or "". Exact spelling goes before other upper and
    // lower case; of several, the one made last; `from` itself only if there is no other.
    QString find(const QString &text, const QString &from) const;
    bool isExact(const QString &text, const QString &id) const { return label(id) == text; }
    // How to write a link to a page: its name, or if `free` says that this text is taken,
    // with the day it was made. "" for a page that is missing or cannot be read.
    QString label(const QString &id) const;
    QString labelFor(const QString &id, const std::function<bool(const QString &)> &free) const;
    // Whether labelFor() could have given this text.
    bool isLabelOf(const QString &text, const QString &id) const;

private:
    QString datedLabel(const QString &id) const;
    QHash<QString, BoardStore::Info> m_pages;
    QHash<QString, QStringList> m_byName; // ids, by lower case label
};

// Notes as shown: links to renamed pages carry the new names. The title line is left
// alone, because it is the name of the page itself.
struct RefreshedLinks {
    QString notes;
    PageLinks links;
    struct Change { qsizetype start, was, is; }; // start in the original, and both lengths
    QList<Change> changes;
    // Where a position in the original notes is now.
    qsizetype placeOf(qsizetype position) const;
};
RefreshedLinks refreshedLinks(const QString &notes, const PageLinks &links, const PageNames &names, const QString &self);

}
