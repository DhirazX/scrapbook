#pragma once
#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QQmlEngine>
#include <QTimer>

#include <stop_token>

namespace scrapbook {

struct FoundItem {
    bool isPage = false;
    QString target; // the page's id, or the day as "yyyy-MM-dd"
    QString title;
    QString when;
    QString snippet; // ready to show; the match is in <b>
    int position = -1; // of the match in the notes or entry, or -1
    int length = 0;
    QDateTime time;
};

// Finds things in pages and the journal together, on a worker thread, newest first.
// With an empty query: what was worked on lately, to get back to it quickly.
class SearchModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    Q_PROPERTY(QString openPage MEMBER m_openPage) // left out of the recent ones
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(int count READ count NOTIFY busyChanged)

public:
    enum Role { IsPageRole = Qt::UserRole, TargetRole, TitleRole, WhenRole, SnippetRole, PositionRole, LengthRole };

    explicit SearchModel(QObject *parent = nullptr);
    ~SearchModel() override;

    QString query() const { return m_query; }
    void setQuery(const QString &query);
    // Searches again; files may have changed.
    Q_INVOKABLE void refresh();
    bool busy() const { return m_busy; }
    int count() const { return int(m_found.size()); }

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
    QString m_openPage;
    QList<FoundItem> m_found;
    bool m_busy = false;
    QTimer m_delay;
    std::stop_source m_stop;
    QFutureWatcher<QList<FoundItem>> m_watcher;
};

}
