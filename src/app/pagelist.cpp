#include "app/pagelist.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace scrapbook {

void PageList::setLibrary(BoardLibrary *library)
{
    if (m_library == library)
        return;
    if (m_library)
        disconnect(m_library, nullptr, this, nullptr);
    m_library = library;
    if (library) {
        connect(library, &QAbstractItemModel::modelReset, this, &PageList::update);
        connect(library, &QAbstractItemModel::dataChanged, this, &PageList::onDataChanged);
        connect(library, &BoardLibrary::boardChanged, this, &PageList::onOpenPageChanged);
        connect(library, &BoardLibrary::stateChanged, this, &PageList::onOpenPageChanged);
        connect(library, &QObject::destroyed, this, &PageList::update);
    }
    update();
    emit libraryChanged();
}

void PageList::setPinned(const QStringList &ids)
{
    if (m_pinned == ids)
        return;
    m_pinned = ids;
    update();
    emit pinnedChanged();
}

int PageList::rowOf(const QString &id) const
{
    const auto it = std::ranges::find(m_rows, id, &Row::id);
    return it == m_rows.end() ? -1 : int(it - m_rows.begin());
}

void PageList::onOpenPageChanged()
{
    // This also comes with every key typed in a title, so pages with a file are left alone.
    const int row = m_library ? rowOf(m_library->boardId()) : -1;
    if (row < 0 || m_rows[row].fresh || std::ranges::any_of(m_rows, &Row::fresh))
        update();
}

void PageList::onDataChanged(const QModelIndex &first, const QModelIndex &last, const QList<int> &roles)
{
    if (roles == QList<int>{BoardLibrary::CurrentRole})
        return; // the view knows which page is open
    if (roles != QList<int>{BoardLibrary::NameRole} || first != last) {
        update();
        return;
    }
    // A title being typed: every key comes through here.
    const int row = rowOf(first.data(BoardLibrary::IdRole).toString());
    if (row < 0)
        return;
    m_rows[row].name = first.data(BoardLibrary::NameRole).toString();
    emit dataChanged(index(row), index(row), {NameRole});
}

QList<PageList::Row> PageList::wanted() const
{
    QList<Row> pinned, others;
    if (!m_library)
        return pinned;
    const QSet<QString> pins(m_pinned.begin(), m_pinned.end());
    const int count = m_library->rowCount();
    others.reserve(count);
    for (int i = 0; i < count; ++i) {
        const QModelIndex at = m_library->index(i);
        Row row{at.data(BoardLibrary::IdRole).toString(), at.data(BoardLibrary::NameRole).toString(),
                {}, at.data(BoardLibrary::WhenRole).toString(), at.data(BoardLibrary::ReadableRole).toBool()};
        if (const QString beginning = at.data(BoardLibrary::BeginningRole).toString(); !beginning.isEmpty())
            row.about += QStringLiteral("  ·  ") + (beginning.size() > 60 ? beginning.left(59).trimmed() + u'…' : beginning);
        row.pinned = pins.contains(row.id);
        row.group = row.pinned ? tr("pinned") : at.data(BoardLibrary::GroupRole).toString();
        (row.pinned ? pinned : others).append(std::move(row));
    }
    const QString open = m_library->boardId();
    const auto isOpen = [&](const Row &row) { return row.id == open; };
    if (!open.isEmpty() && m_library->editable() && std::ranges::none_of(pinned, isOpen) && std::ranges::none_of(others, isOpen)) {
        Row row{open, m_library->name(), BoardLibrary::tr("today"), tr("kept once there is something on it")};
        row.fresh = true;
        others.prepend(std::move(row));
    }
    // In the order they were pinned, so that writing on one does not shuffle them.
    std::ranges::stable_sort(pinned, {}, [this](const Row &row) { return m_pinned.indexOf(row.id); });
    return pinned + others;
}

void PageList::update()
{
    const QList<Row> next = wanted();
    if (next == m_rows)
        return;
    emit aboutToUpdate();
    const auto before = m_rows.size();
    QHash<QString, int> places;
    for (int i = 0; i < next.size(); ++i)
        places.insert(next[i].id, i);
    // A row that changes its group is taken out and put back, because the view does not
    // redo the headings for rows that merely say something else.
    const auto stays = [&](const Row &row) {
        const auto place = places.constFind(row.id);
        return place != places.cend() && next[*place].group == row.group;
    };
    const auto kept = std::ranges::count_if(m_rows, stays);

    if (kept == 0 || before - kept > 20 || next.size() - kept > 20) { // another folder, say
        beginResetModel();
        m_rows = next;
        endResetModel();
    } else {
        for (int i = int(before) - 1; i >= 0; --i) {
            if (stays(m_rows[i]))
                continue;
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
        for (int i = 0; i < m_rows.size(); ++i) {
            const Row &row = next[places[m_rows[i].id]];
            if (m_rows[i] == row)
                continue;
            m_rows[i] = row;
            emit dataChanged(index(i), index(i));
        }
        for (int i = 0; i < next.size();) {
            if (i < m_rows.size() && m_rows[i].id == next[i].id) {
                ++i;
                continue;
            }
            // One that has to go further down is moved itself, not all those after it.
            if (i + 1 < m_rows.size() && m_rows[i + 1].id == next[i].id) {
                const int to = std::min(places[m_rows[i].id], int(m_rows.size()) - 1);
                beginMoveRows({}, i, i, {}, to + 1);
                m_rows.move(i, to);
                endMoveRows();
                continue;
            }
            const int from = rowOf(next[i].id);
            if (from < 0) {
                beginInsertRows({}, i, i);
                m_rows.insert(i, next[i]);
                endInsertRows();
            } else {
                beginMoveRows({}, from, from, {}, i);
                m_rows.move(from, i);
                endMoveRows();
            }
        }
    }
    if (before != m_rows.size())
        emit countChanged();
    emit updated();
}

QVariant PageList::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Row &row = m_rows[index.row()];
    switch (role) {
    case IdRole:
        return row.id;
    case Qt::DisplayRole:
    case NameRole:
        return row.name;
    case GroupRole:
        return row.group;
    case AboutRole:
        return row.about;
    case ReadableRole:
        return row.readable;
    case PinnedRole:
        return row.pinned;
    case FreshRole:
        return row.fresh;
    default:
        return {};
    }
}

QHash<int, QByteArray> PageList::roleNames() const
{
    return {{IdRole, "boardId"}, {NameRole, "name"}, {GroupRole, "group"},
            {AboutRole, "about"}, {ReadableRole, "readable"}, {PinnedRole, "pinned"}, {FreshRole, "fresh"}};
}

}
