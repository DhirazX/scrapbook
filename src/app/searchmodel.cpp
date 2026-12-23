#include "app/searchmodel.h"

#include "app/qmltypes.h"
#include "board/boardstore.h"
#include "board/pagesearch.h"
#include "journal/journalstore.h"

#include <QLocale>
#include <QtConcurrentRun>

#include <algorithm>

namespace scrapbook {
namespace {

constexpr int kMostFound = 200;
constexpr int kRecentPages = 6;
constexpr int kRecentDays = 2;

QString html(const Snippet &match)
{
    const QStringView s = match.snippet;
    return s.first(match.matchStart).toString().toHtmlEscaped() + QStringLiteral("<b>")
        + s.sliced(match.matchStart, match.matchLength).toString().toHtmlEscaped() + QStringLiteral("</b>")
        + s.sliced(match.matchStart + match.matchLength).toString().toHtmlEscaped();
}

QString shortDay(QDate day)
{
    const QDate today = QDate::currentDate();
    if (day == today)
        return SearchModel::tr("today");
    if (day == today.addDays(-1))
        return SearchModel::tr("yesterday");
    return QLocale().toString(day, day.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

FoundItem journalDay(QDate day)
{
    FoundItem item;
    item.target = day.toString(Qt::ISODate);
    item.title = QLocale().toString(day, QStringLiteral("dddd, d MMMM yyyy"));
    item.when = SearchModel::tr("journal");
    item.time = day.endOfDay();
    return item;
}

FoundItem page(const QString &id, const QString &name, const QDateTime &modified)
{
    FoundItem item;
    item.isPage = true;
    item.target = id;
    item.title = name;
    item.when = shortDay(modified.date());
    item.time = modified;
    return item;
}

QList<FoundItem> recent(const DataFolder &pages, const DataFolder &journal, const QString &openPage)
{
    QList<FoundItem> found;
    for (const BoardStore::Info &info : BoardStore(pages).list()) {
        if (found.size() == kRecentPages)
            break;
        if (info.id == openPage || !info.readable)
            continue;
        found.append(page(info.id, info.name, info.modified));
        found.last().snippet = info.beginning.toHtmlEscaped();
    }
    const JournalStore store(journal);
    const QList<QDate> days = store.dates();
    for (qsizetype i = days.size() - 1; i >= 0 && i >= days.size() - kRecentDays; --i) {
        found.append(journalDay(days[i]));
        found.last().snippet = store.load(days[i]).text.simplified().left(120).toHtmlEscaped();
    }
    return found; // pages first: they are what one goes back to
}

QList<FoundItem> search(const DataFolder &pages, const DataFolder &journal, const QString &query, std::stop_token stop)
{
    QList<FoundItem> found;
    for (const PageHit &hit : searchPages(pages.entries, query, kMostFound, stop)) {
        FoundItem item = page(hit.id, hit.name, hit.modified);
        item.snippet = html(hit.match);
        item.position = int(hit.match.position);
        item.length = int(hit.match.matchLength);
        found.append(item);
    }
    for (const SearchHit &hit : searchJournal(journal.entries, query, kMostFound, stop)) {
        FoundItem item = journalDay(hit.date);
        item.snippet = html(hit);
        item.position = int(hit.position);
        item.length = int(hit.matchLength);
        found.append(item);
    }
    std::ranges::stable_sort(found, std::ranges::greater{}, &FoundItem::time);
    return found;
}

}

SearchModel::SearchModel(QObject *parent) : QAbstractListModel(parent)
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(80);
    connect(&m_delay, &QTimer::timeout, this, &SearchModel::start);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &SearchModel::finish);
}

SearchModel::~SearchModel()
{
    m_stop.request_stop();
    m_watcher.waitForFinished();
}

void SearchModel::setQuery(const QString &query)
{
    if (m_query == query)
        return;
    m_query = query;
    emit queryChanged();
    refresh();
}

void SearchModel::refresh()
{
    m_stop.request_stop();
    m_busy = true;
    m_delay.start();
    emit busyChanged();
}

void SearchModel::start()
{
    m_stop = std::stop_source();
    // Replacing the future drops any result still coming from an older query.
    m_watcher.setFuture(QtConcurrent::run(
        [pages = sharedSettings()->boards(), journal = sharedSettings()->journal(), query = m_query,
         open = m_openPage, stop = m_stop.get_token()] {
            return query.trimmed().isEmpty() ? recent(pages, journal, open) : search(pages, journal, query, stop);
        }));
}

void SearchModel::finish()
{
    if (m_delay.isActive())
        return; // the query has changed since; another search is about to start
    beginResetModel();
    m_found = m_watcher.result();
    endResetModel();
    m_busy = false;
    emit busyChanged();
}

int SearchModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant SearchModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const FoundItem &item = m_found[index.row()];
    switch (role) {
    case IsPageRole:
        return item.isPage;
    case TargetRole:
        return item.target;
    case TitleRole:
        return item.title;
    case WhenRole:
        return item.when;
    case SnippetRole:
        return item.snippet;
    case PositionRole:
        return item.position;
    case LengthRole:
        return item.length;
    default:
        return {};
    }
}

QHash<int, QByteArray> SearchModel::roleNames() const
{
    return {{IsPageRole, "isPage"}, {TargetRole, "target"}, {TitleRole, "title"}, {WhenRole, "when"},
            {SnippetRole, "snippet"}, {PositionRole, "position"}, {LengthRole, "matchLength"}};
}

}
