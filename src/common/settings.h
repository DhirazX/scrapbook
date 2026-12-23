#pragma once
#include <QFileInfo>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace scrapbook {

struct DataFolder {
    QString entries;        // holds the day folders, or the board files
    QString backups;
    bool mustExist = false; // chosen by the user, so a missing folder is a problem, not a fresh start
    bool operator==(const DataFolder &) const = default;
};

// Everything the user can adjust. Values are validated on reading: anything
// unknown in the file falls back to its default. Setters save at once.
class Settings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(ColorMode colorMode READ colorMode WRITE setColorMode NOTIFY colorModeChanged)
    Q_PROPERTY(PaperStyle paperStyle READ paperStyle WRITE setPaperStyle NOTIFY paperStyleChanged)
    Q_PROPERTY(WritingFont writingFont READ writingFont WRITE setWritingFont NOTIFY writingFontChanged)
    Q_PROPERTY(TextSize textSize READ textSize WRITE setTextSize NOTIFY textSizeChanged)
    Q_PROPERTY(Accent accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(QString journalFolder READ journalFolder NOTIFY journalFolderChanged)
    Q_PROPERTY(QString boardsFolder READ boardsFolder NOTIFY boardsFolderChanged)
    Q_PROPERTY(StartOn startOn READ startOn WRITE setStartOn NOTIFY startOnChanged)
    // Remembered by the app, not shown: the page last open, and the notes' share of the window.
    Q_PROPERTY(double notesShare READ notesShare WRITE setNotesShare NOTIFY notesShareChanged)
    Q_PROPERTY(bool notesHidden READ notesHidden WRITE setNotesHidden NOTIFY notesHiddenChanged)
    Q_PROPERTY(bool sidebarOpen READ sidebarOpen WRITE setSidebarOpen NOTIFY sidebarOpenChanged)
    Q_PROPERTY(QStringList pinnedPages READ pinnedPages NOTIFY pinnedPagesChanged)
    Q_PROPERTY(QString lastBoard READ lastBoard WRITE setLastBoard NOTIFY lastChanged)
    Q_PROPERTY(QString notice READ notice CONSTANT)
    Q_PROPERTY(bool journalFolderIsDefault READ journalFolderIsDefault NOTIFY journalFolderChanged)
    Q_PROPERTY(bool boardsFolderIsDefault READ boardsFolderIsDefault NOTIFY boardsFolderChanged)

public:
    enum ColorMode { Light, Dark, FollowSystem };
    Q_ENUM(ColorMode)
    enum PaperStyle { Ruled, Dotted, Grid, Plain };
    Q_ENUM(PaperStyle)
    enum WritingFont { Handwriting, Serif, NerdFont }; // entries and notes only
    Q_ENUM(WritingFont)
    enum TextSize { Small, Medium, Large }; // default Medium
    Q_ENUM(TextSize)
    enum Accent { Rust, Moss, Ocean, Plum };
    Q_ENUM(Accent)

    enum StartOn { LastUsed /* page */, StartJournal, StartBoard /* a new page */ };
    Q_ENUM(StartOn)

    explicit Settings(QObject *parent = nullptr); // uses settingsFile() and defaultRoot()
    Settings(const QString &file, const QString &root, QObject *parent = nullptr);

    ColorMode colorMode() const { return m_colorMode; }
    void setColorMode(ColorMode mode);
    PaperStyle paperStyle() const { return m_paperStyle; }
    void setPaperStyle(PaperStyle style);
    WritingFont writingFont() const { return m_writingFont; }
    void setWritingFont(WritingFont font);
    TextSize textSize() const { return m_textSize; }
    void setTextSize(TextSize size);
    Accent accent() const { return m_accent; }
    void setAccent(Accent accent);

    StartOn startOn() const { return m_startOn; }
    void setStartOn(StartOn start);
    double notesShare() const { return m_notesShare; }
    void setNotesShare(double share);
    bool notesHidden() const { return m_notesHidden; }
    void setNotesHidden(bool hidden);
    bool sidebarOpen() const { return m_sidebarOpen; }
    void setSidebarOpen(bool open);
    // Ids of pages kept at the top of the list, here so that pinning never touches a page's
    // file. An id stays when its page cannot be found: the folder may be on another drive.
    QStringList pinnedPages() const { return m_pinnedPages; }
    // Returns "" or the reason; then nothing has changed.
    Q_INVOKABLE QString setPinned(const QString &id, bool pinned);
    QString lastBoard() const { return m_lastBoard; }
    void setLastBoard(const QString &id);

    DataFolder journal() const;
    DataFolder boards() const;
    QString journalFolder() const { return journal().entries; } // absolute
    QString boardsFolder() const { return boards().entries; }
    bool journalFolderIsDefault() const { return m_journalFolder.isEmpty(); }
    bool boardsFolderIsDefault() const { return m_boardsFolder.isEmpty(); }

    // See "Changing a folder" in SPEC section 3. An empty URL means the default folder.
    // Returns "" on success, else a readable reason; then nothing has been switched.
    // Never deletes or overwrites a file. Unsaved text must be flushed first.
    Q_INVOKABLE QString changeJournalFolder(const QUrl &folder);
    Q_INVOKABLE QString changeBoardsFolder(const QUrl &folder);
    // Whether the last successful change found files already there and so copied nothing.
    Q_INVOKABLE bool usedExistingFiles() const { return m_usedExisting; }
    // Something the user should know about how the settings loaded, or "".
    QString notice() const { return m_notice; }
    Q_INVOKABLE bool folderExists(const QString &path) const { return QFileInfo(path).isDir(); }

signals:
    void colorModeChanged();
    void paperStyleChanged();
    void writingFontChanged();
    void textSizeChanged();
    void accentChanged();
    void startOnChanged();
    void lastChanged();
    void notesShareChanged();
    void notesHiddenChanged();
    void sidebarOpenChanged();
    void pinnedPagesChanged();
    void journalFolderChanged();
    void boardsFolderChanged();

private:
    QSettings m_file;
    QString m_root;
    ColorMode m_colorMode = Light;
    PaperStyle m_paperStyle = Ruled;
    WritingFont m_writingFont = Handwriting;
    TextSize m_textSize = Medium;
    Accent m_accent = Rust;
    StartOn m_startOn = LastUsed;
    double m_notesShare = 0.4;
    bool m_notesHidden = false;
    bool m_sidebarOpen = true;
    QStringList m_pinnedPages;
    QString m_lastBoard;
    QString m_journalFolder; // empty = default
    QString m_boardsFolder;
    bool m_usedExisting = false;
    QString m_notice;
};

}
