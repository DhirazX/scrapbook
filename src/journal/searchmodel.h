#pragma once
#include "journal/journalsearch.h"

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QQmlEngine>
#include <QTimer>

#include <stop_token>

namespace scrapbook {

// Search results for the current query, found on a worker thread.
class SearchModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int count READ count NOTIFY busyChanged)

public:
    enum Role { DayRole = Qt::UserRole, TitleRole, SnippetRole, PositionRole, LengthRole };

    explicit SearchModel(QObject *parent = nullptr);
    ~SearchModel() override;

    QString query() const { return m_query; }
    void setQuery(const QString &query);
    bool busy() const { return m_busy; }
    int count() const { return int(m_hits.size()); }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void queryChanged();
    void busyChanged();

private:
    void start();
    void finish();

    QString m_query;
    QList<SearchHit> m_hits;
    bool m_busy = false;
    QTimer m_delay;
    std::stop_source m_stop;
    QFutureWatcher<QList<SearchHit>> m_watcher;
};

}
