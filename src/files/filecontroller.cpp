#include "files/filecontroller.h"

#include "app/qmltypes.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputMethod>
#include <QtConcurrentRun>

#include <utility>

namespace scrapbook {
namespace {

// Saving puts a new file in place of the old one, so the folder counts too.
bool canBeChanged(const QString &path)
{
    const QFileInfo real(QFileInfo(path).canonicalFilePath());
    return real.isWritable() && QFileInfo(real.path()).isWritable();
}

}

FileController::FileController(QObject *parent) : FileController(sharedSettings()->fileBackups(), parent) {}

FileController::FileController(QString backups, QObject *parent) : QObject(parent), m_backups(std::move(backups))
{
    m_pool.setMaxThreadCount(1);
    m_quiet.setSingleShot(true);
    m_quiet.setInterval(500);
    m_atMost.setSingleShot(true);
    m_atMost.setInterval(1000);
    connect(&m_editor, &MarkdownEditor::edited, this, &FileController::onEdited);
    connect(&m_quiet, &QTimer::timeout, this, &FileController::saveInBackground);
    connect(&m_atMost, &QTimer::timeout, this, &FileController::saveInBackground);
    connect(&m_watcher, &QFutureWatcherBase::finished, this, &FileController::finishBackgroundSave);
}

FileController::~FileController()
{
    flush();
    disconnect(&m_editor, nullptr, this, nullptr); // our members are about to go
}

void FileController::setEditor(QQuickItem *editor)
{
    if (m_editor.item() == editor)
        return;
    m_editor.setItem(editor);
    // An editor may hold line breaks and the like differently. That is not an edit.
    if (m_state == Saved && !m_saving)
        m_savedText = text();
    emit editorChanged();
}

QString FileController::name() const { return QFileInfo(m_path).fileName(); }
QString FileController::baseName() const { return QFileInfo(m_path).completeBaseName(); }

// Files of the same name in other folders keep theirs apart.
QString FileController::backups() const
{
    const QByteArray folder = QCryptographicHash::hash(QFileInfo(m_path).path().toUtf8(), QCryptographicHash::Sha256);
    return m_backups + u'/' + QString::fromLatin1(folder.toHex().first(12));
}

WriteResult FileController::save(const QString &text, OnConflict onConflict) const
{
    return writeFile(m_path, encodeText(text, m_shape), m_fingerprint, backups(), onConflict);
}

bool FileController::open(const QString &path)
{
    if (path.isEmpty())
        return false;
    const QString wanted = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (wanted == m_path && m_state != Unreadable) {
        refresh();
        return true;
    }
    if (!flush())
        return false;
    const bool other = wanted != m_path;
    m_path = wanted;
    m_editor.setPlain(plain());
    if (other)
        emit pathChanged();
    show(readTextFile(m_path));
    m_editor.setCaret(0);
    emit shown();
    return true;
}

bool FileController::close(bool anyway)
{
    if (!flush() && !anyway)
        return false;
    m_quiet.stop();
    m_atMost.stop();
    m_path.clear();
    m_shape = {};
    m_fingerprint.clear();
    m_editor.load({});
    m_savedText = text();
    setState(Saved);
    emit pathChanged();
    return true;
}

void FileController::show(const TextFile &file)
{
    m_quiet.stop();
    m_atMost.stop();
    const bool readable = file.status == ReadResult::Ok;
    const bool locked = readable && !canBeChanged(m_path);
    m_editor.load(file.text, !readable || locked);
    m_savedText = text(); // as the editor holds it, so only real edits count as changes
    m_shape = file.shape;
    m_fingerprint = file.fingerprint;
    if (!readable)
        setState(Unreadable, file.status == ReadResult::Missing ? tr("%1 isn't there any more.").arg(name()) : file.error);
    else if (locked)
        setState(Locked, tr("%1 can only be read, not changed.").arg(name()));
    else
        setState(Saved);
}

void FileController::onEdited()
{
    if (m_path.isEmpty() || m_state == Unreadable || m_state == Locked || m_state == Conflict)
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

void FileController::saveInBackground()
{
    if (m_saving)
        return; // finishBackgroundSave() starts another if needed
    m_quiet.stop();
    m_atMost.stop();
    m_savingText = text();
    if (m_path.isEmpty() || (m_savingText == m_savedText && m_state != SaveFailed))
        return;
    m_saving = true;
    m_watcher.setFuture(QtConcurrent::run(&m_pool,
        [path = m_path, data = encodeText(m_savingText, m_shape), expected = m_fingerprint, backups = backups()] {
            return writeFile(path, data, expected, backups);
        }));
}

void FileController::finishBackgroundSave()
{
    if (!m_saving)
        return; // flush() already dealt with it
    m_saving = false;
    applyResult(m_watcher.result(), m_savingText);
    if (m_state == Unsaved && !m_quiet.isActive())
        m_quiet.start();
}

void FileController::applyResult(const WriteResult &result, const QString &saved)
{
    switch (result.status) {
    case WriteResult::Saved:
    case WriteResult::Unchanged:
        m_fingerprint = result.fingerprint;
        m_savedText = saved;
        setState(text() == saved ? Saved : Unsaved);
        break;
    case WriteResult::Conflict:
        setState(Conflict, tr("%1 was changed by another program.").arg(name()));
        break;
    case WriteResult::Error:
        setState(SaveFailed, result.error);
        break;
    }
}

bool FileController::flush()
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
    if (m_path.isEmpty() || m_state == Unreadable || m_state == Locked)
        return true; // there is nothing of ours to lose
    const QString current = text();
    if (current != m_savedText || m_state == SaveFailed)
        applyResult(save(current), current);
    return m_state == Saved;
}

void FileController::keepMine()
{
    if (m_state != Conflict)
        return;
    const QString current = text();
    applyResult(save(current, OnConflict::Overwrite), current);
}

void FileController::useDisk()
{
    if (m_state != Conflict)
        return;
    // Never trade readable text for nothing, and keep a copy of what is replaced.
    const TextFile file = readTextFile(m_path);
    if (file.status != ReadResult::Ok) {
        setState(Conflict, tr("The file on disk can't be used: %1")
                               .arg(file.status == ReadResult::Missing ? tr("it is gone.") : file.error));
        return;
    }
    if (const QString problem = keepCopy(m_path, encodeText(text(), m_shape), backups()); !problem.isEmpty()) {
        setState(Conflict, tr("Your version could not be backed up first: %1").arg(problem));
        return;
    }
    show(file);
}

void FileController::refresh()
{
    if (m_path.isEmpty() || m_saving || (m_state != Saved && m_state != Unreadable && m_state != Locked))
        return;
    const TextFile file = readTextFile(m_path);
    if (m_state == Unreadable) {
        if (file.status == ReadResult::Ok)
            show(file);
        return;
    }
    if (file.status == ReadResult::Error || (file.status == ReadResult::Ok && file.fingerprint == m_fingerprint
                                             && (m_state == Locked) != canBeChanged(m_path)))
        return;
    if (file.status == ReadResult::Missing) {
        // What is on screen may be the only copy left.
        setState(Conflict, tr("%1 is gone. Your text is still here.").arg(name()));
        return;
    }
    const int caret = m_editor.caret();
    show(file);
    m_editor.setCaret(caret);
}

void FileController::setState(State state, const QString &message)
{
    if (m_state == state && m_message == message)
        return;
    m_state = state;
    m_message = message;
    emit stateChanged();
}

}
