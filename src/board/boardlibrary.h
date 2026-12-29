#pragma once
#include "board/boarddocument.h"
#include "board/boardstore.h"
#include "board/pagelinks.h"
#include "journal/markdowneditor.h"

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QQmlEngine>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>

#include <optional>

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
    Q_PROPERTY(QString pictureFolder READ pictureFolder NOTIFY pictureFolderChanged) // of a PictureStore
    Q_PROPERTY(int count READ rowCountForQml NOTIFY listChanged)
    // Pages whose notes link to this one, as {id, name}, last changed first.
    Q_PROPERTY(QVariantList linkedFrom READ linkedFrom NOTIFY linkedFromChanged)
    Q_PROPERTY(QString linkProblem READ linkProblem NOTIFY linkProblemChanged) // why a page could not be made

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
    // Where a place in the notes on disk is in the notes on screen.
    Q_INVOKABLE int placeOf(int positionInFile) const { return int(m_shown.placeOf(positionInFile) + m_added); }
    Q_INVOKABLE bool step(int direction); // -1 older, 1 newer
    // A blank page named by when it is ("Wednesday evening", then "Wednesday evening 2", ...). No file is
    // written, and it is not in this list, until it has content.
    Q_INVOKABLE bool newBoard();
    // The given board if it exists, else the newest, else a blank one.
    Q_INVOKABLE bool openLast(const QString &preferredId);

    Q_INVOKABLE QString rename(const QString &id, const QString &name); // "" or the reason; any board
    Q_INVOKABLE QString trash(const QString &id);                       // if current, opens another
    // Opens a copy of a page as a new one, "Name copy". The open page is saved first.
    // "" or the reason; then nothing was made.
    Q_INVOKABLE QString duplicate(const QString &id);
    // Opens a new page holding a copy of `notes`. Their title names it, or else `name`.
    // The open page is saved first. "" or the reason; then nothing was made.
    Q_INVOKABLE QString newPageFrom(const QString &name, const QString &notes);
    Q_INVOKABLE bool flush();
    Q_INVOKABLE void keepMine();
    Q_INVOKABLE void useDisk();
    Q_INVOKABLE void refresh(); // also relists
    bool setFolder(const DataFolder &folder);

    // Links to other pages; in librarylinks.cpp. None of the ones that only look write anything.
    QVariantList linkedFrom() const;
    QString pictureFolder() const { return m_store.folder().entries + QStringLiteral("/pictures"); }
    QString linkProblem() const { return m_linkProblem; }
    Q_INVOKABLE void forgetLinkProblem() { setLinkProblem({}); }
    // What a link being typed could lead to, as {id, name, when}, last used first. Ends with
    // {id: "", name} to make a page, unless there is one called exactly that.
    Q_INVOKABLE QVariantList linkTargets(const QString &query) const;
    // These two finish the link being typed; the second makes a page for it, staying here.
    Q_INVOKABLE bool linkTo(const QString &id);
    Q_INVOKABLE bool linkToNew(const QString &name);
    Q_INVOKABLE bool insertLink(const QString &id, int position); // for a page dropped there
    // Saves, then opens the page; one that does not exist is made. False: still here.
    Q_INVOKABLE bool followLink(const QString &text);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override; // boardId, name, when, group, beginning, readable, current

signals:
    void boardChanged();
    void stateChanged();
    void listChanged();
    void holdListChanged();
    void pictureFolderChanged();
    void linkedFromChanged();
    void linkProblemChanged();

private:
    int rowCountForQml() const { return rowCount(); }
    Board current() const; // what is on screen, ready to be saved
    bool isNew() const { return m_fingerprint.isEmpty() && m_document.isEmpty() && !m_document.hasDraft()
                                      && notesAreBlank(); }
    // Nothing, or only the title a new page starts with.
    bool notesAreBlank() const
    {
        const QString text = m_notes.text().trimmed();
        return text.isEmpty() || text == m_untouched.trimmed();
    }
    void setTitle(const QString &name);
    void onNotesEdited();
    bool isDirty() const;
    void show(const BoardStore::Loaded &loaded);
    void showNew();
    QString freshName() const;
    QString copyName(const QString &name) const;
    const BoardStore::Info *info(const QString &id) const;
    void relist();
    void onEdited();
    void saveInBackground();
    void finishBackgroundSave();
    void applyResult(const WriteResult &result, const Board &saved);
    void setState(State state, const QString &message = {});

    QString neighbour(int direction) const;

    void setUpLinks();
    const PageNames &names() const;
    QString resolve(const QString &text) const; // the page a link here leads to, or ""
    QString textFor(const QString &id) const;   // how to write a new link to a page
    QString makePage(const QString &name);      // its id, or "" and a linkProblem
    void listHasChanged(const QList<BoardStore::Info> &before);
    QVariantList findLinkedFrom() const;
    void updateLinkedFrom();
    void setLinkProblem(const QString &problem);

    BoardDocument m_document;
    MarkdownEditor m_notes;
    BoardStore m_store;
    Board m_board;      // id and name as shown, elements as last saved or loaded
    QHash<QString, BoardDocument::History> m_histories; // of boards opened earlier
    QString m_savedName;
    QByteArray m_fingerprint; // empty until the board has a file
    QString m_openedAs;       // the name when there is no title line
    QString m_untouched;      // the notes a new page starts with
    qsizetype m_added = 0;    // title put above the notes since they were read
    State m_state = Saved;
    QString m_message;
    QList<BoardStore::Info> m_list;

    PageLinks m_links;        // of the open page, also ones deleted since, for undo
    RefreshedLinks m_shown;   // how its links were renamed since they were read
    QStringList m_visited;    // pages opened, latest first
    mutable std::optional<PageNames> m_names; // of m_list, made when first needed
    mutable std::optional<QVariantList> m_linkedFrom; // from when it is first asked for, after startup
    QString m_linkProblem;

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
