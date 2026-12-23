#include "journal/searchmodel.h"

#include "app/qmltypes.h"

#include <QLocale>
#include <QtConcurrentRun>

namespace scrapbook {

SearchModel::SearchModel(QObject *parent) : QAbstractListModel(parent)
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(120);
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
    m_stop.request_stop();
    m_busy = true;
    m_delay.start();
    emit queryChanged();
    emit busyChanged();
}

void SearchModel::start()
{
    m_stop = std::stop_source();
    // Replacing the future drops any result still coming from an older query.
    m_watcher.setFuture(QtConcurrent::run(
        [entries = sharedSettings()->journalFolder(), query = m_query, stop = m_stop.get_token()] {
            return searchJournal(entries, query, 200, stop);
        }));
}

void SearchModel::finish()
{
    if (m_delay.isActive())
        return; // the query has changed since; another search is about to start
    beginResetModel();
    m_hits = m_watcher.result();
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
    const SearchHit &hit = m_hits[index.row()];
    switch (role) {
    case DayRole:
        return hit.date.toString(Qt::ISODate);
    case TitleRole:
        return QLocale().toString(hit.date, QStringLiteral("ddd, d MMM yyyy"));
    case SnippetRole: {
        const QStringView s = hit.snippet;
        return QString(s.first(hit.matchStart).toString().toHtmlEscaped() + QStringLiteral("<b>")
                       + s.sliced(hit.matchStart, hit.matchLength).toString().toHtmlEscaped()
                       + QStringLiteral("</b>")
                       + s.sliced(hit.matchStart + hit.matchLength).toString().toHtmlEscaped());
    }
    case PositionRole:
        return hit.position;
    case LengthRole:
        return hit.matchLength;
    default:
        return {};
    }
}

QHash<int, QByteArray> SearchModel::roleNames() const
{
    return {{DayRole, "day"}, {TitleRole, "title"}, {SnippetRole, "snippet"},
            {PositionRole, "position"}, {LengthRole, "matchLength"}};
}

}
