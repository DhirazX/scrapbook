#pragma once
#include "board/boarddocument.h"
#include "board/boardstore.h"
#include "journal/markdowneditor.h"

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QQmlEngine>
#include <QThreadPool>
#include <QTimer>

namespace scrapbook {

// The list of pages (as a model) and the one that is open, notes and drawing, saved in the
// background exactly as JournalController does for entries.
class BoardLibrary : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(scrapbook::BoardDocument *document READ document CONSTANT)
    Q_PROPERTY(scrapbook::MarkdownEditor *notes READ notes CONSTANT)
    // Pages made before and after this one.
    Q_PROPERTY(bool hasOlder READ hasOlder NOTIFY listChanged)
    Q_PROPERTY(bool hasNewer READ hasNewer NOTIFY listChanged)
    Q_PROPERTY(QString boardId READ boardId NOTIFY boardChanged)
    Q_PROPERTY(QString name READ name NOTIFY boardChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(bool editable READ editable NOTIFY stateChanged) // false when Unreadable
    // While true the rows stay as they are, so that a rename is not interrupted.
    Q_PROPERTY(bool holdList READ holdList WRITE setHoldList NOTIFY holdListChanged)
    Q_PROPERTY(int count READ rowCountForQml NOTIFY listChanged)

public:
    enum State { Saved, Unsaved, SaveFailed, Conflict, Unreadable }; // as in JournalController
    Q_ENUM(State)
    enum Role { IdRole = Qt::UserRole, NameRole, WhenRole /* "14:05" or "12 Dec" */,
                GroupRole /* "today", "yesterday", "this week", "november" */, BeginningRole,
                ReadableRole, CurrentRole };

    explicit BoardLibrary(QObject *parent = nullptr); // follows sharedSettings()->boards()
    BoardLibrary(DataFolder folder, QObject *parent);
    ~BoardLibrary() override;

    BoardDocument *document() { return &m_document; }
    MarkdownEditor *notes() { return &m_notes; }
    bool hasOlder() const { return !neighbour(-1).isEmpty(); }
    bool hasNewer() const { return !neighbour(1).isEmpty(); }
    QString boardId() const { return m_board.id; }
    QString name() const { return m_board.name; }
    State state() const { return m_state; }
    QString message() const { return m_message; }
    bool holdList() const { return m_holdList; }
    void setHoldList(bool hold);
    bool editable() const { return m_state != Unreadable; }

    // Each of these saves the current board first and returns false, changing
    // nothing, if that fails.
    Q_INVOKABLE bool openBoard(const QString &id);
    Q_INVOKABLE bool step(int direction); // -1 older, 1 newer
    // A blank page named by date ("Page Dec 23", then "Page Dec 23 (2)", ...). No file is
    // written, and it is not listed, until it has content. Reuses the current one if blank.
    Q_INVOKABLE bool newBoard();
    // The given board if it exists, else the newest, else a blank one.
    Q_INVOKABLE bool openLast(const QString &preferredId);

    Q_INVOKABLE QString rename(const QString &id, const QString &name); // "" or the reason; any board
    Q_INVOKABLE QString trash(const QString &id);                       // if current, opens another
    Q_INVOKABLE bool flush();
    Q_INVOKABLE void keepMine();
    Q_INVOKABLE void useDisk();
    Q_INVOKABLE void refresh(); // also relists
    bool setFolder(const DataFolder &folder);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override; // boardId, name, when, group, beginning, readable, current

signals:
    void boardChanged();
    void stateChanged();
    void listChanged();
    void holdListChanged();

private:
    int rowCountForQml() const { return rowCount(); }
    Board current() const; // what is on screen, ready to be saved
    bool isNew() const { return m_fingerprint.isEmpty() && m_document.isEmpty() && !m_document.hasDraft()
                                      && m_notes.text().trimmed().isEmpty(); }
    bool isDirty() const;
    void show(const BoardStore::Loaded &loaded);
    void showNew();
    QString freshName() const;
    const BoardStore::Info *info(const QString &id) const;
    void relist();
    void onEdited();
    void saveInBackground();
    void finishBackgroundSave();
    void applyResult(const WriteResult &result, const Board &saved);
    void setState(State state, const QString &message = {});

    QString neighbour(int direction) const;

    BoardDocument m_document;
    MarkdownEditor m_notes;
    BoardStore m_store;
    Board m_board;      // id and name as shown, elements as last saved or loaded
    QHash<QString, BoardDocument::History> m_histories; // of boards opened earlier
    QString m_savedName;
    QByteArray m_fingerprint; // empty until the board has a file
    bool m_named = false;     // the user chose the name of a new board
    State m_state = Saved;
    QString m_message;
    QList<BoardStore::Info> m_list;

    bool m_holdList = false;
    bool m_loading = false;
    QTimer m_quiet;  // saves shortly after drawing pauses
    QTimer m_atMost; // and at least this often while it continues
    QThreadPool m_pool;
    QFutureWatcher<WriteResult> m_watcher;
    bool m_saving = false;
    Board m_savingBoard;
};

}
