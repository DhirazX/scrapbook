#include "board/boardlibrary.h"

#include "app/qmltypes.h"
#include "board/pagetitle.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QInputMethod>
#include <QLocale>
#include <QRegularExpression>
#include <QtConcurrentRun>

#include <algorithm>
#include <utility>

namespace scrapbook {
namespace {

QString missingFolder(const DataFolder &folder)
{
    // The store words this problem; any well-formed id brings it out.
    if (!folder.mustExist || QFileInfo(folder.entries).isDir())
        return {};
    return BoardStore(folder).load(QStringLiteral("board")).error;
}

}

BoardLibrary::BoardLibrary(QObject *parent) : BoardLibrary(sharedSettings()->boards(), parent)
{
    connect(sharedSettings(), &Settings::boardsFolderChanged, this,
            [this] { setFolder(sharedSettings()->boards()); });
}

BoardLibrary::BoardLibrary(DataFolder folder, QObject *parent)
    : QAbstractListModel(parent), m_store(std::move(folder))
{
    m_pool.setMaxThreadCount(1);
    m_quiet.setSingleShot(true);
    m_quiet.setInterval(500);
    m_atMost.setSingleShot(true);
    m_atMost.setInterval(1000);
    connect(&m_quiet, &QTimer::timeout, this, &BoardLibrary::saveInBackground);
    connect(&m_atMost, &QTimer::timeout, this, &BoardLibrary::saveInBackground);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &BoardLibrary::finishBackgroundSave);
    connect(&m_document, &BoardDocument::changed, this, &BoardLibrary::onEdited);
    connect(&m_document, &BoardDocument::draftChanged, this, &BoardLibrary::onEdited);
    connect(&m_notes, &MarkdownEditor::edited, this, &BoardLibrary::onNotesEdited);
    connect(&m_notes, &MarkdownEditor::itemChanged, this, [this] {
        // An editor may hold line breaks and the like differently. That is not an edit.
        if (m_state == Saved && !m_saving)
            m_board.notes = m_notes.text();
    });
    setUpLinks();
    m_list = m_store.list();
    showNew();
}

BoardLibrary::~BoardLibrary()
{
    flush();
    // Nothing may call back into members that are being destroyed.
    disconnect(&m_document, nullptr, this, nullptr);
    disconnect(&m_notes, nullptr, this, nullptr);
}

Board BoardLibrary::current() const
{
    return {m_board.id, m_board.name, m_document.elementsWithDraft(), m_notes.text(), m_links};
}

bool BoardLibrary::isDirty() const
{
    if (isNew())
        return false; // a blank board is not worth a file, whatever its name
    // Unchanged elements share their data, so this is quick even for large boards.
    return m_board.name != m_savedName || m_notes.text() != m_board.notes
        || m_document.elementsWithDraft() != m_board.elements
        || (m_links != m_board.links && usedLinks(m_links, m_board.notes) != usedLinks(m_board.links, m_board.notes));
}

void BoardLibrary::show(const BoardStore::Loaded &loaded)
{
    m_quiet.stop();
    m_atMost.stop();
    if (m_document.canUndo() || m_document.canRedo())
        m_histories.insert(m_board.id, m_document.history());
    const bool sameBoard = m_board.id == loaded.board.id;
    const int caret = m_notes.caret();
    m_board = loaded.board;
    // Pages without a title get one when shown. That is not an edit: the file only
    // changes once something else does.
    m_added = 0;
    m_shown = {};
    if (loaded.status != ReadResult::Error) {
        // Likewise links to pages that have been renamed get the new names.
        m_shown = refreshedLinks(m_board.notes, m_board.links, names(), m_board.id);
        m_board.notes = std::exchange(m_shown.notes, {});
        m_board.links = m_shown.links;
        const Titled agreed = titled(m_board.name, m_board.notes);
        m_board.name = agreed.name;
        m_board.notes = agreed.notes;
        m_added = agreed.added;
    }
    m_links = m_board.links;
    if (!sameBoard) {
        m_visited.removeOne(m_board.id);
        m_visited.prepend(m_board.id);
        setLinkProblem({});
    }
    m_savedName = m_openedAs = m_board.name;
    m_untouched.clear();
    m_fingerprint = loaded.fingerprint;
    m_loading = true;
    m_document.load(m_board.elements);
    if (const auto it = m_histories.constFind(m_board.id); it != m_histories.cend())
        m_document.restore(*it);
    m_notes.load(m_board.notes, loaded.status == ReadResult::Error);
    if (sameBoard)
        m_notes.setCaret(caret); // only a newer version of what was open
    m_loading = false;
    m_board.elements = m_document.elements(); // as the document holds them
    m_board.notes = m_notes.text();
    if (loaded.status == ReadResult::Error)
        setState(Unreadable, loaded.error);
    else
        setState(Saved);
    emit boardChanged();
    if (!m_list.isEmpty())
        emit dataChanged(index(0), index(rowCount() - 1), {CurrentRole, NameRole}); // a title may say more than the name
    emit listChanged(); // what is older and newer than this
    updateLinkedFrom();
}

void BoardLibrary::showNew()
{
    BoardStore::Loaded blank;
    blank.status = ReadResult::Missing;
    blank.board = {BoardStore::newId(), freshName(), {}, {}, {}};
    // Say at once that a chosen folder is gone, not only after something was drawn.
    if (blank.error = missingFolder(m_store.folder()); !blank.error.isEmpty())
        blank.status = ReadResult::Error;
    show(blank);
    m_untouched = m_notes.text();
}

QString BoardLibrary::freshName() const
{
    const QString day = automaticName(QDateTime::currentDateTime());
    // Counted within the week; the list tells older ones apart by their dates.
    const QDateTime recent = QDateTime::currentDateTime().addDays(-6);
    const auto taken = [&](const QString &wanted) {
        return std::ranges::any_of(m_list, [&](const BoardStore::Info &i) { return i.name == wanted && i.modified > recent; });
    };
    QString name = day;
    for (int i = 2; taken(name); ++i)
        name = QStringLiteral("%1 %2").arg(day).arg(i);
    return name;
}

const BoardStore::Info *BoardLibrary::info(const QString &id) const
{
    const auto it = std::ranges::find(m_list, id, &BoardStore::Info::id);
    return it == m_list.end() ? nullptr : &*it;
}

void BoardLibrary::setHoldList(bool hold)
{
    if (m_holdList == hold)
        return;
    m_holdList = hold;
    emit holdListChanged();
    if (!hold)
        relist();
}

void BoardLibrary::relist()
{
    QList<BoardStore::Info> next = m_store.list();
    if (m_holdList)
        return; // caught up with when released
    const QList<BoardStore::Info> before = m_list;
    if (std::ranges::equal(next, m_list, {}, &BoardStore::Info::id, &BoardStore::Info::id)) {
        // Same rows: keep the view's scroll position and any rename in progress.
        m_list = std::move(next);
        if (!m_list.isEmpty())
            emit dataChanged(index(0), index(rowCount() - 1));
    } else {
        beginResetModel();
        m_list = std::move(next);
        endResetModel();
    }
    listHasChanged(before);
    emit listChanged();
}

bool BoardLibrary::openBoard(const QString &id)
{
    if (id == m_board.id && m_state != Unreadable)
        return true;
    if (!flush())
        return false;
    relist();
    if (!info(id)) // only what is really in the folder, whatever the id says
        return false;
    const auto loaded = m_store.load(id);
    if (loaded.status == ReadResult::Missing)
        return false;
    show(loaded);
    return true;
}

QString BoardLibrary::neighbour(int direction) const
{
    // Like leafing through a notebook: in the order pages were made, whatever was edited since.
    const BoardStore::Info *open = info(m_board.id);
    const QString here = open ? open->made() : m_board.id;
    const BoardStore::Info *best = nullptr;
    QString bestMade;
    for (const BoardStore::Info &other : m_list) {
        const QString made = other.made();
        if (other.id == m_board.id || (direction < 0 ? made >= here : made <= here))
            continue;
        if (!best || (direction < 0 ? made > bestMade : made < bestMade)) {
            best = &other;
            bestMade = made;
        }
    }
    return best ? best->id : QString();
}

bool BoardLibrary::step(int direction)
{
    const QString id = neighbour(direction);
    return !id.isEmpty() && openBoard(id);
}

bool BoardLibrary::newBoard()
{
    if (!flush())
        return false;
    relist();
    showNew();
    return true;
}

bool BoardLibrary::openLast(const QString &preferredId)
{
    if (!flush())
        return false;
    relist();
    QString id;
    if (info(preferredId)) {
        id = preferredId;
    } else {
        const auto newest = std::ranges::find(m_list, true, &BoardStore::Info::readable);
        if (newest != m_list.end())
            id = newest->id;
    }
    return !id.isEmpty() && openBoard(id) ? true : newBoard();
}

QString BoardLibrary::rename(const QString &id, const QString &name)
{
    const QString clean = name.simplified().left(200);
    if (clean.isEmpty())
        return tr("A page needs a name.");

    if (id != m_board.id) {
        auto loaded = m_store.load(id);
        if (loaded.status == ReadResult::Missing) {
            relist();
            return tr("That page is no longer there.");
        }
        if (loaded.status == ReadResult::Error)
            return loaded.error;
        if (!titleOf(loaded.board.notes).isEmpty() && titleOf(loaded.board.notes) == loaded.board.name)
            loaded.board.notes = withTitle(loaded.board.notes, clean);
        loaded.board.name = clean;
        const WriteResult result = m_store.save(loaded.board, loaded.fingerprint);
        relist();
        return result.status == WriteResult::Saved || result.status == WriteResult::Unchanged
            ? QString() : result.error;
    }

    if (m_state == Unreadable || !flush())
        return m_message;
    const QString before = m_board.name;
    setTitle(clean);
    if (!flush()) {
        const QString problem = m_message;
        setTitle(before); // it is still called this on disk
        return problem;
    }
    return {};
}

void BoardLibrary::setTitle(const QString &name)
{
    m_openedAs = name; // what it goes back to if the title line is emptied
    const QString notes = m_notes.text(), next = withTitle(notes, name);
    if (next != notes) {
        const bool had = !titleOf(notes).isEmpty();
        const qsizetype end = notes.indexOf(u'\n');
        const QString line = next.left(next.indexOf(u'\n') < 0 ? next.size() : next.indexOf(u'\n'));
        m_notes.replaceStart(!had ? 0 : end < 0 ? notes.size() : end, had ? line : line + u'\n');
    }
    onNotesEdited();
}

void BoardLibrary::onNotesEdited()
{
    // The first line and the name are one thing.
    if (!m_loading && m_state != Unreadable) {
        const QString title = titleOf(m_notes.text());
        const QString name = title.isEmpty() ? m_openedAs : title;
        if (name != m_board.name) {
            m_board.name = name;
            emit boardChanged();
            for (int i = 0; i < m_list.size(); ++i) {
                if (m_list[i].id == m_board.id)
                    emit dataChanged(index(i), index(i), {NameRole});
            }
        }
    }
    onEdited();
}

QString BoardLibrary::trash(const QString &id)
{
    if (id != m_board.id) {
        const QString problem = m_store.trash(id);
        relist();
        return problem;
    }
    if (!flush())
        return m_message; // the trash should get the latest version, not an old one
    if (const QString problem = m_store.trash(id); !problem.isEmpty())
        return problem;
    relist();
    showNew();
    openLast({});
    return {};
}

QString BoardLibrary::copyName(const QString &name) const
{
    // A copy of "Plan copy" is "Plan copy 2", not "Plan copy copy".
    static const QRegularExpression ending(QStringLiteral(" %1(?: \\d+)?\\z").arg(QRegularExpression::escape(tr("copy"))));
    const QString first = QString(name).remove(ending).left(180) + u' ' + tr("copy");
    const auto taken = [&](const QString &wanted) {
        return std::ranges::any_of(m_list, [&](const BoardStore::Info &i) { return i.name.compare(wanted, Qt::CaseInsensitive) == 0; });
    };
    QString next = first;
    for (int i = 2; taken(next); ++i)
        next = QStringLiteral("%1 %2").arg(first).arg(i);
    return next;
}

QString BoardLibrary::duplicate(const QString &id)
{
    if (!flush())
        return m_message;
    const auto loaded = m_store.load(id);
    relist(); // for a name that is free, and to drop a row whose file is gone
    if (loaded.status == ReadResult::Missing)
        return tr("That page is no longer there.");
    if (loaded.status == ReadResult::Error)
        return loaded.error;

    Board copy = loaded.board;
    copy.id = BoardStore::newId();
    for (Element &e : copy.elements)
        e.id = newElementId();
    const Titled agreed = titled(copy.name, copy.notes); // as it is shown when opened
    copy.name = copyName(agreed.name);
    copy.notes = withTitle(agreed.notes, copy.name);
    if (const QString title = titleOf(copy.notes); !title.isEmpty())
        copy.name = title;
    // Expects no file, so it can never land on top of another page.
    const WriteResult result = m_store.save(copy, {});
    relist();
    if (result.status != WriteResult::Saved)
        return result.error.isEmpty() ? tr("The copy could not be saved.") : result.error;
    openBoard(copy.id);
    return {};
}

QString BoardLibrary::newPageFrom(const QString &name, const QString &notes)
{
    if (!flush())
        return m_message.isEmpty() ? tr("The page that is open could not be saved.") : m_message;
    Board page{BoardStore::newId(), titleOf(notes), {}, notes, {}};
    if (page.name.isEmpty()) {
        const Titled agreed = titled(name.simplified().left(200), notes);
        page.name = agreed.name;
        page.notes = agreed.notes;
    }
    // Expects no file, so it can never land on top of another page.
    const WriteResult result = m_store.save(page, {});
    relist();
    if (result.status != WriteResult::Saved)
        return result.error.isEmpty() ? tr("The page could not be saved.") : result.error;
    openBoard(page.id);
    return {};
}

void BoardLibrary::onEdited()
{
    if (m_loading || m_state == Unreadable || m_state == Conflict)
        return;
    if (!m_saving && !isDirty()) {
        m_quiet.stop();
        m_atMost.stop();
        setState(Saved);
        return;
    }
    if (m_state != SaveFailed)
        setState(Unsaved);
    m_quiet.start();
    if (!m_atMost.isActive())
        m_atMost.start();
}

void BoardLibrary::saveInBackground()
{
    if (m_saving)
        return; // finishBackgroundSave() starts another if needed
    m_quiet.stop();
    m_atMost.stop();
    if (m_state == Conflict || m_state == Unreadable || (!isDirty() && m_state != SaveFailed))
        return;
    m_savingBoard = current();
    m_saving = true;
    m_watcher.setFuture(QtConcurrent::run(&m_pool,
        [store = m_store, board = m_savingBoard, expected = m_fingerprint]() mutable {
            return store.save(board, expected);
        }));
}

void BoardLibrary::finishBackgroundSave()
{
    if (!m_saving)
        return; // flush() already dealt with it
    m_saving = false;
    applyResult(m_watcher.result(), m_savingBoard);
    if (m_state == Unsaved && !m_quiet.isActive())
        m_quiet.start();
}

void BoardLibrary::applyResult(const WriteResult &result, const Board &saved)
{
    switch (result.status) {
    case WriteResult::Saved:
    case WriteResult::Unchanged:
        m_fingerprint = result.fingerprint;
        m_board.elements = saved.elements;
        m_board.notes = saved.notes;
        m_board.links = saved.links;
        if (result.status == WriteResult::Saved) {
            m_added = 0; // the file has the title and the names now
            m_shown = {};
        }
        m_savedName = saved.name;
        setState(isDirty() ? Unsaved : Saved);
        relist();
        break;
    case WriteResult::Conflict:
        setState(Conflict, tr("This page was changed by another program."));
        break;
    case WriteResult::Error:
        setState(SaveFailed, result.error);
        break;
    }
}

bool BoardLibrary::flush()
{
    if (qGuiApp)
        QGuiApplication::inputMethod()->commit(); // half-typed Nepali and the like
    if (m_saving) {
        m_watcher.waitForFinished();
        m_saving = false;
        applyResult(m_watcher.result(), m_savingBoard);
    }
    m_quiet.stop();
    m_atMost.stop();
    if (m_state == Conflict)
        return false;
    if (m_state == Unreadable)
        return true; // not editable, so there is nothing of ours to lose
    if (isDirty()) {
        const Board board = current();
        applyResult(m_store.save(board, m_fingerprint), board);
    } else {
        setState(Saved); // also after a failed save whose changes were undone
    }
    return m_state == Saved;
}

void BoardLibrary::keepMine()
{
    if (m_state != Conflict)
        return;
    const Board board = current();
    applyResult(m_store.save(board, m_fingerprint, OnConflict::Overwrite), board);
}

void BoardLibrary::useDisk()
{
    if (m_state != Conflict && m_state != Unreadable)
        return;
    if (m_state == Unreadable) {
        refresh();
        return;
    }
    const auto loaded = m_store.load(m_board.id);
    // Never trade a visible drawing for nothing, and keep a copy of what is replaced.
    if (loaded.status == ReadResult::Error) {
        setState(Conflict, tr("The file on disk can't be used: %1").arg(loaded.error));
        return;
    }
    if (const QString problem = m_store.keepCopy(current()); !problem.isEmpty()) {
        setState(Conflict, tr("Your version could not be backed up first: %1").arg(problem));
        return;
    }
    if (loaded.status == ReadResult::Missing)
        showNew();
    else
        show(loaded);
    relist();
}

void BoardLibrary::refresh()
{
    relist();
    if (m_saving || (m_state != Saved && m_state != Unreadable))
        return;
    if (m_state == Unreadable) {
        if (!missingFolder(m_store.folder()).isEmpty())
            return;
        const auto loaded = m_store.load(m_board.id);
        if (loaded.status == ReadResult::Ok)
            show(loaded);
        else if (loaded.status == ReadResult::Missing) {
            showNew(); // the folder is back, or the damaged file was removed
            openLast({});
        }
        return;
    }
    if (m_fingerprint.isEmpty()) {
        if (!missingFolder(m_store.folder()).isEmpty())
            showNew();
        return;
    }
    // Compare first: reading is quick, building a large board is not.
    const ReadResult file = readFile(m_store.folder().entries + u'/' + m_board.id + QStringLiteral(".json"));
    if (file.status == ReadResult::Error || (file.status == ReadResult::Ok && file.fingerprint == m_fingerprint))
        return;
    if (file.status == ReadResult::Missing) {
        if (m_document.isEmpty() && !m_document.hasDraft() && notesAreBlank())
            showNew();
        else // what is on screen may be the only copy left
            setState(Conflict, tr("The file for this page is gone. What you made is still here."));
        return;
    }
    if (m_document.hasDraft()) { // loading would throw away what is being typed
        setState(Conflict, tr("This page was changed by another program."));
        return;
    }
    const auto loaded = m_store.load(m_board.id);
    if (loaded.status == ReadResult::Ok)
        show(loaded);
}

bool BoardLibrary::setFolder(const DataFolder &folder)
{
    if (folder == m_store.folder())
        return true;
    if (!flush())
        return false; // unsaved work belongs in the folder it was made for
    const QString id = m_board.id;
    const bool wasNew = isNew();
    m_store = BoardStore(folder);
    emit pictureFolderChanged();
    relist();
    showNew();
    return wasNew ? true : openLast(id);
}

void BoardLibrary::setState(State state, const QString &message)
{
    if (m_state == state && m_message == message)
        return;
    m_state = state;
    m_message = message;
    emit stateChanged();
}

int BoardLibrary::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_list.size());
}

QVariant BoardLibrary::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const BoardStore::Info &board = m_list[index.row()];
    switch (role) {
    case IdRole:
        return board.id;
    case Qt::DisplayRole:
    case NameRole:
        return board.id == m_board.id && m_state != Unreadable ? m_board.name : board.name;
    case WhenRole: { // beside the group, so the time is enough for the first two
        const QDate day = board.modified.date();
        const QDate today = QDate::currentDate();
        if (day == today || day == today.addDays(-1))
            return QLocale().toString(board.modified.time(), QLocale::ShortFormat);
        return QLocale().toString(day, day.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
    }
    case GroupRole: {
        const QDate day = board.modified.date();
        const QDate today = QDate::currentDate();
        if (day >= today)
            return tr("today");
        if (day == today.addDays(-1))
            return tr("yesterday");
        if (day > today.addDays(-7))
            return tr("this week");
        return QLocale().toString(day, day.year() == today.year() ? QStringLiteral("MMMM") : QStringLiteral("MMMM yyyy")).toLower();
    }
    case BeginningRole:
        return board.beginning;
    case ReadableRole:
        return board.readable;
    case CurrentRole:
        return board.id == m_board.id;
    default:
        return {};
    }
}

QHash<int, QByteArray> BoardLibrary::roleNames() const
{
    return {{IdRole, "boardId"}, {NameRole, "name"}, {WhenRole, "when"},
            {GroupRole, "group"}, {BeginningRole, "beginning"},
            {ReadableRole, "readable"}, {CurrentRole, "current"}};
}

}
