#pragma once
#include "files/textfile.h"
#include "journal/markdowneditor.h"

#include <QFutureWatcher>
#include <QQmlEngine>
#include <QThreadPool>
#include <QTimer>

namespace scrapbook {

// Connects one TextEdit to one text file of the user's, edited where it is and saved in the
// background exactly as JournalController does for entries. Backups go to our own folder.
class FileController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *editor READ editor WRITE setEditor NOTIFY editorChanged)
    Q_PROPERTY(scrapbook::MarkdownEditor *markdown READ markdown CONSTANT)
    Q_PROPERTY(QString path READ path NOTIFY pathChanged) // "" while none is open
    Q_PROPERTY(QString name READ name NOTIFY pathChanged) // as in "list.txt"
    Q_PROPERTY(QString baseName READ baseName NOTIFY pathChanged) // as in "list"
    Q_PROPERTY(bool plain READ plain NOTIFY pathChanged)  // not Markdown
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)

public:
    enum State { Saved, Unsaved, SaveFailed, Conflict, Unreadable, // as in JournalController
                 Locked }; // can be read but not changed
    Q_ENUM(State)

    explicit FileController(QObject *parent = nullptr);
    FileController(QString backups, QObject *parent);
    ~FileController() override;

    MarkdownEditor *markdown() { return &m_editor; }
    QQuickItem *editor() const { return m_editor.item(); }
    void setEditor(QQuickItem *editor);
    QString path() const { return m_path; }
    QString name() const;
    QString baseName() const;
    bool plain() const { return !isMarkdownFile(m_path); }
    State state() const { return m_state; }
    QString message() const { return m_message; }

    // Saves the one that is open first. False if that failed; then it stays open.
    // A file that cannot be shown is opened too, and says why.
    Q_INVOKABLE bool open(const QString &path);
    Q_INVOKABLE bool openUrl(const QUrl &file) { return open(file.toLocalFile()); }
    // False if something could not be saved; `anyway` lets go of that.
    Q_INVOKABLE bool close(bool anyway = false);
    Q_INVOKABLE bool flush();
    Q_INVOKABLE void keepMine();
    Q_INVOKABLE void useDisk();
    Q_INVOKABLE void refresh();

signals:
    void editorChanged();
    void pathChanged();
    void stateChanged();
    void shown(); // another file is in the editor now

private:
    QString text() const { return m_editor.text(); }
    QString backups() const;
    WriteResult save(const QString &text, OnConflict onConflict = OnConflict::Refuse) const;
    void show(const TextFile &file);
    void onEdited();
    void saveInBackground();
    void finishBackgroundSave();
    void applyResult(const WriteResult &result, const QString &saved);
    void setState(State state, const QString &message = {});

    QString m_backups;
    MarkdownEditor m_editor;
    QString m_path;
    TextShape m_shape;
    QString m_savedText;
    QByteArray m_fingerprint;
    State m_state = Saved;
    QString m_message;

    QTimer m_quiet;  // saves shortly after typing pauses
    QTimer m_atMost; // and at least this often while typing continues
    QThreadPool m_pool;
    QFutureWatcher<WriteResult> m_watcher;
    bool m_saving = false;
    QString m_savingText;
};

}
