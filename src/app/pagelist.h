#pragma once
#include "board/boardlibrary.h"

#include <QAbstractListModel>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>

namespace scrapbook {

// The library's pages as the sidebar shows them: pinned ones first, under their own heading.
// It is on screen while writing, so each save changes only the rows that differ; a list that
// started over would lose its scroll position. A page just begun is listed at once, although
// it gets a file only when there is something on it.
class PageList : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(scrapbook::BoardLibrary *library READ library WRITE setLibrary NOTIFY libraryChanged)
    Q_PROPERTY(QStringList pinned READ pinned WRITE setPinned NOTIFY pinnedChanged) // ids
    Q_PROPERTY(int count READ rowCountForQml NOTIFY countChanged)

public:
    enum Role { IdRole = Qt::UserRole, NameRole, GroupRole /* "pinned", or as in BoardLibrary */,
                AboutRole /* when it was changed, and how the notes begin */, ReadableRole, PinnedRole,
                FreshRole /* the open page, not in a file yet */ };

    explicit PageList(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    BoardLibrary *library() const { return m_library; }
    void setLibrary(BoardLibrary *library);
    QStringList pinned() const { return m_pinned; }
    void setPinned(const QStringList &ids);

    Q_INVOKABLE int rowOf(const QString &id) const; // or -1
    Q_INVOKABLE void update(); // also when a new day has begun: "today" is then "yesterday"

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override; // boardId, name, group, about, readable, pinned, fresh

signals:
    void libraryChanged();
    void pinnedChanged();
    void countChanged();
    void aboutToUpdate(); // around changes to which rows there are, or where
    void updated();

private:
    struct Row {
        QString id, name, group, about;
        bool readable = true, pinned = false, fresh = false;
        bool operator==(const Row &) const = default;
    };
    int rowCountForQml() const { return rowCount(); }
    QList<Row> wanted() const;
    void onOpenPageChanged();
    void onDataChanged(const QModelIndex &first, const QModelIndex &last, const QList<int> &roles);

    QPointer<BoardLibrary> m_library;
    QStringList m_pinned;
    QList<Row> m_rows;
};

}
