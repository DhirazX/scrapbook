#pragma once
#include "journal/journalstore.h"
#include "journal/markdownhighlighter.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

class QTextDocument;

namespace scrapbook {

// Connects one TextEdit to the journal on disk: opening days, autosaving in the
// background, and list keys. Days cross into QML as "yyyy-MM-dd" strings, because
// JavaScript dates carry a time zone and can slip to the neighbouring day.
class JournalController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *editor READ editor WRITE setEditor NOTIFY editorChanged)
    // Changing either clears undo history, since it restyles the whole entry.
    Q_PROPERTY(int lineHeight READ lineHeight WRITE setLineHeight NOTIFY metricsChanged)
    Q_PROPERTY(int textSize READ textSize WRITE setTextSize NOTIFY metricsChanged)
    Q_PROPERTY(QString day READ day NOTIFY dayChanged)
    Q_PROPERTY(QString title READ title NOTIFY dayChanged)
    Q_PROPERTY(QString today READ today NOTIFY dayChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY dayChanged)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(QStringList daysWithEntries READ daysWithEntries NOTIFY daysWithEntriesChanged)

public:
    enum State {
        Saved,
        Unsaved,
        SaveFailed, // text is only in memory; retried on the next change or flush
        Conflict,   // changed on disk; waits for keepMine() or useDisk()
        Unreadable, // the file exists but cannot be shown; it is left alone
    };
    Q_ENUM(State)

    explicit JournalController(QObject *parent = nullptr);
    JournalController(DataFolder folder, QObject *parent);
    ~JournalController() override;

    QQuickItem *editor() const { return m_editor; }
    void setEditor(QQuickItem *editor);
    QString day() const { return m_date.toString(Qt::ISODate); }
    QString title() const;
    QString today() const { return QDate::currentDate().toString(Qt::ISODate); }
    State state() const { return m_state; }
    QString message() const { return m_message; }
    QStringList daysWithEntries() const { return m_days; }

    int lineHeight() const { return m_lineHeight; }
    void setLineHeight(int height);
    int textSize() const { return m_textSize; }
    void setTextSize(int size);
    // Starts using another folder, staying on the same day. Flush first.
    void setFolder(const DataFolder &folder);

    Q_INVOKABLE void setColors(const QColor &faint, const QColor &accent);
    // The next day that may be opened: tomorrow never is, unless it already has an entry.
    bool canGoForward() const { return mayOpen(m_date.addDays(1)); }
    // The beginning of a day's entry, as written.
    Q_INVOKABLE QString preview(const QString &day) const;

    // Saves the current day first. False if that failed, or the day is in the future;
    // then stays put.
    Q_INVOKABLE bool open(const QString &day);
    Q_INVOKABLE bool openToday() { return open(today()); }
    Q_INVOKABLE bool step(int days);
    // Saves now and waits for it. True if nothing is left unsaved.
    Q_INVOKABLE bool flush();
    Q_INVOKABLE void keepMine();
    Q_INVOKABLE void useDisk();
    // Picks up edits made by other programs. Call when the window gets focus.
    Q_INVOKABLE void refresh();

signals:
    void editorChanged();
    void dayChanged();
    void entryShown(); // another day, or another version of this one, is now in the editor
    void metricsChanged();
    void stateChanged();
    void daysWithEntriesChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QTextDocument *document() const;
    QString text() const;
    void show(const JournalStore::Entry &entry);
    bool mayOpen(QDate date) const;
    void listDays();
    void applyLineHeight();
    void onEdited();
    void saveInBackground();
    void finishBackgroundSave();
    void applyResult(const WriteResult &result, const QString &saved);
    void setState(State state, const QString &message = {});
    void noteEntry(bool exists);

    JournalStore m_store;
    MarkdownHighlighter m_highlighter;
    QPointer<QQuickItem> m_editor;
    int m_lineHeight = 38;
    int m_textSize = 22;

    QDate m_date;
    QString m_savedText;
    QByteArray m_fingerprint;
    State m_state = Saved;
    QString m_message;
    QStringList m_days;

    bool m_loading = false;
    QTimer m_quiet;  // saves shortly after typing pauses
    QTimer m_midnight; // notices a new day while the window stays open
    QDate m_knownToday = QDate::currentDate();
    QTimer m_atMost; // and at least this often while typing continues
    QThreadPool m_pool;
    QFutureWatcher<WriteResult> m_watcher;
    bool m_saving = false;
    QString m_savingText;
};

}
