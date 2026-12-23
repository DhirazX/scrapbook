#include "journal/journalcontroller.h"

#include "app/qmltypes.h"

#include <QGuiApplication>
#include <QInputMethod>
#include <QLocale>
#include <QtConcurrentRun>

#include <algorithm>

namespace scrapbook {

JournalController::JournalController(QObject *parent)
    : JournalController(sharedSettings()->journal(), parent)
{
    connect(sharedSettings(), &Settings::journalFolderChanged, this,
            [this] { setFolder(sharedSettings()->journal()); });
}

JournalController::JournalController(DataFolder folder, QObject *parent)
    : QObject(parent), m_store(std::move(folder)), m_date(QDate::currentDate())
{
    m_pool.setMaxThreadCount(1);
    m_quiet.setSingleShot(true);
    m_quiet.setInterval(500);
    m_atMost.setSingleShot(true);
    m_atMost.setInterval(1000);
    connect(&m_editor, &MarkdownEditor::edited, this, &JournalController::onEdited);
    connect(&m_quiet, &QTimer::timeout, this, &JournalController::saveInBackground);
    connect(&m_atMost, &QTimer::timeout, this, &JournalController::saveInBackground);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &JournalController::finishBackgroundSave);
    connect(&m_midnight, &QTimer::timeout, this, [this] {
        if (const QDate now = QDate::currentDate(); now != m_knownToday) {
            m_knownToday = now;
            emit dayChanged();
        }
    });
    m_midnight.start(30'000);
    listDays();
}

void JournalController::listDays()
{
    m_days.clear();
    const auto dates = m_store.dates();
    for (const QDate date : dates)
        m_days.append(date.toString(Qt::ISODate));
    emit daysWithEntriesChanged();
    emit dayChanged(); // canGoForward may differ
}

void JournalController::setFolder(const DataFolder &folder)
{
    if (folder == m_store.folder())
        return;
    if (!flush())
        return; // unsaved text belongs in the folder it was written for, so stay there
    m_store = JournalStore(folder);
    listDays();
    show(m_store.load(m_date));
}

JournalController::~JournalController()
{
    flush();
    disconnect(&m_editor, nullptr, this, nullptr); // our members are about to go
}

void JournalController::setEditor(QQuickItem *editor)
{
    if (m_editor.item() == editor)
        return;
    if (m_editor.item())
        flush();
    m_editor.setItem(editor);
    if (editor)
        show(m_store.load(m_date));
    emit editorChanged();
}

QString JournalController::title() const
{
    const QString format = m_date.year() == QDate::currentDate().year()
        ? QStringLiteral("dddd, d MMMM") : QStringLiteral("dddd, d MMMM yyyy");
    return QLocale().toString(m_date, format);
}

void JournalController::show(const JournalStore::Entry &entry)
{
    m_quiet.stop();
    m_atMost.stop();
    m_editor.load(entry.text, entry.status == ReadResult::Error);
    m_savedText = text(); // as the editor holds it, so only real edits count as changes
    m_fingerprint = entry.fingerprint;
    if (entry.status == ReadResult::Error)
        setState(Unreadable, entry.error);
    else
        setState(Saved);
    emit entryShown();
}

bool JournalController::open(const QString &day)
{
    const QDate date = QDate::fromString(day, Qt::ISODate);
    if (!date.isValid())
        return false;
    if (date == m_date) {
        emit dayChanged(); // "today" may have moved on past midnight
        return true;
    }
    if (!mayOpen(date) || !flush())
        return false;
    m_date = date;
    show(m_store.load(date));
    emit dayChanged();
    return true;
}

bool JournalController::mayOpen(QDate date) const
{
    return date <= QDate::currentDate() || m_days.contains(date.toString(Qt::ISODate));
}

QString JournalController::preview(const QString &day) const
{
    constexpr int length = 600;
    if (day == this->day())
        return text().left(length);
    const QDate date = QDate::fromString(day, Qt::ISODate);
    return date.isValid() ? m_store.load(date).text.left(length) : QString();
}

bool JournalController::step(int days)
{
    return open(m_date.addDays(days).toString(Qt::ISODate));
}

void JournalController::onEdited()
{
    if (m_state == Unreadable || m_state == Conflict)
        return;
    if (!m_saving && text() == m_savedText) {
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

void JournalController::saveInBackground()
{
    if (m_saving)
        return; // finishBackgroundSave() starts another if needed
    m_quiet.stop();
    m_atMost.stop();
    m_savingText = text();
    if (m_savingText == m_savedText && m_state != SaveFailed)
        return;
    m_saving = true;
    m_watcher.setFuture(QtConcurrent::run(&m_pool,
        [store = m_store, date = m_date, content = m_savingText, expected = m_fingerprint]() mutable {
            return store.save(date, content, expected);
        }));
}

void JournalController::finishBackgroundSave()
{
    if (!m_saving)
        return; // flush() already dealt with it
    m_saving = false;
    applyResult(m_watcher.result(), m_savingText);
    if (m_state == Unsaved && !m_quiet.isActive())
        m_quiet.start();
}

void JournalController::applyResult(const WriteResult &result, const QString &saved)
{
    switch (result.status) {
    case WriteResult::Saved:
    case WriteResult::Unchanged:
        m_fingerprint = result.fingerprint;
        m_savedText = saved;
        noteEntry(!m_fingerprint.isEmpty() && !saved.trimmed().isEmpty());
        setState(text() == saved ? Saved : Unsaved);
        break;
    case WriteResult::Conflict:
        setState(Conflict, tr("This entry was changed by another program."));
        break;
    case WriteResult::Error:
        setState(SaveFailed, result.error);
        break;
    }
}

bool JournalController::flush()
{
    if (qGuiApp)
        QGuiApplication::inputMethod()->commit(); // half-typed Nepali and the like
    if (m_saving) {
        m_watcher.waitForFinished();
        m_saving = false;
        applyResult(m_watcher.result(), m_savingText);
    }
    m_quiet.stop();
    m_atMost.stop();
    if (m_state == Conflict)
        return false;
    if (m_state == Unreadable)
        return true; // read-only, so there is nothing of ours to lose
    const QString current = text();
    if (current != m_savedText || m_state == SaveFailed)
        applyResult(m_store.save(m_date, current, m_fingerprint), current);
    return m_state == Saved;
}

void JournalController::keepMine()
{
    if (m_state != Conflict)
        return;
    const QString current = text();
    applyResult(m_store.save(m_date, current, m_fingerprint, OnConflict::Overwrite), current);
}

void JournalController::useDisk()
{
    if (m_state != Conflict && m_state != Unreadable)
        return;
    const auto entry = m_store.load(m_date);
    if (m_state == Conflict) {
        // Never trade readable text for nothing, and keep a copy of what is replaced.
        if (entry.status == ReadResult::Error) {
            setState(Conflict, tr("The file on disk can't be used: %1").arg(entry.error));
            return;
        }
        if (const QString problem = m_store.keepCopy(m_date, text()); !problem.isEmpty()) {
            setState(Conflict, tr("Your version could not be backed up first: %1").arg(problem));
            return;
        }
    }
    show(entry);
    noteEntry(!entry.text.trimmed().isEmpty());
}

void JournalController::refresh()
{
    emit dayChanged();
    if ((m_state != Saved && m_state != Unreadable) || m_saving || !m_editor.item())
        return;
    const auto entry = m_store.load(m_date);
    if (m_state == Unreadable) {
        if (entry.status != ReadResult::Error) {
            listDays();
            show(entry);
        }
        return;
    }
    if (entry.status == ReadResult::Error || entry.fingerprint == m_fingerprint)
        return;
    if (entry.status == ReadResult::Missing && !text().trimmed().isEmpty()) {
        // What is on screen may be the only copy left.
        setState(Conflict, tr("The file for this entry is gone. Your text is still here."));
        return;
    }
    const int caret = m_editor.caret();
    show(entry);
    m_editor.setCaret(caret);
    noteEntry(!entry.text.trimmed().isEmpty());
}

void JournalController::setState(State state, const QString &message)
{
    if (m_state == state && m_message == message)
        return;
    m_state = state;
    m_message = message;
    emit stateChanged();
}

void JournalController::noteEntry(bool exists)
{
    const QString key = day();
    const auto it = std::ranges::lower_bound(m_days, key);
    const bool known = it != m_days.end() && *it == key;
    if (known == exists)
        return;
    if (exists)
        m_days.insert(it, key);
    else
        m_days.erase(it);
    emit daysWithEntriesChanged();
    emit dayChanged(); // canGoForward may differ
}

}
