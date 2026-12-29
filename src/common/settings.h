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
    Q_PROPERTY(WritingWidth writingWidth READ writingWidth WRITE setWritingWidth NOTIFY writingWidthChanged)
    Q_PROPERTY(Accent accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(QString journalFolder READ journalFolder NOTIFY journalFolderChanged)
    Q_PROPERTY(QString boardsFolder READ boardsFolder NOTIFY boardsFolderChanged)
    Q_PROPERTY(StartOn startOn READ startOn WRITE setStartOn NOTIFY startOnChanged)
    // Remembered by the app, not shown: the page last open, and the notes' share of the window.
    Q_PROPERTY(double notesShare READ notesShare WRITE setNotesShare NOTIFY notesShareChanged)
    // Ids of the pages that show only one of their halves. No page is in both.
    Q_PROPERTY(QStringList writingOnly READ writingOnly NOTIFY sidesChanged)
    Q_PROPERTY(QStringList drawingOnly READ drawingOnly NOTIFY sidesChanged)
    Q_PROPERTY(bool sidebarOpen READ sidebarOpen WRITE setSidebarOpen NOTIFY sidebarOpenChanged)
    Q_PROPERTY(QStringList pinnedPages READ pinnedPages NOTIFY pinnedPagesChanged)
    Q_PROPERTY(QString lastBoard READ lastBoard WRITE setLastBoard NOTIFY lastChanged)
    Q_PROPERTY(QString exportFolder READ exportFolder WRITE setExportFolder NOTIFY exportFolderChanged) // absolute
    Q_PROPERTY(int writingZoom READ writingZoom NOTIFY writingZoomChanged) // percent, on top of textSize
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
    enum WritingWidth { Normal, Wide, Full }; // of the lines, where there is room
    Q_ENUM(WritingWidth)
    enum Accent { Rust, Moss, Ocean, Plum };
    Q_ENUM(Accent)

    enum Sides { Both, WritingOnly, DrawingOnly };
    Q_ENUM(Sides)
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
    WritingWidth writingWidth() const { return m_writingWidth; }
    void setWritingWidth(WritingWidth width);
    Accent accent() const { return m_accent; }
    void setAccent(Accent accent);

    StartOn startOn() const { return m_startOn; }
    void setStartOn(StartOn start);
    double notesShare() const { return m_notesShare; }
    void setNotesShare(double share);
    QStringList writingOnly() const { return m_writingOnly; }
    QStringList drawingOnly() const { return m_drawingOnly; }
    Q_INVOKABLE scrapbook::Settings::Sides sidesOf(const QString &page) const;
    Q_INVOKABLE void setSides(const QString &page, scrapbook::Settings::Sides sides);
    bool sidebarOpen() const { return m_sidebarOpen; }
    void setSidebarOpen(bool open);
    // Ids of pages kept at the top of the list, here so that pinning never touches a page's
    // file. An id stays when its page cannot be found: the folder may be on another drive.
    QStringList pinnedPages() const { return m_pinnedPages; }
    // Returns "" or the reason; then nothing has changed.
    Q_INVOKABLE QString setPinned(const QString &id, bool pinned);
    QString lastBoard() const { return m_lastBoard; }
    void setLastBoard(const QString &id);

    QString exportFolder() const; // the documents folder unless another was chosen
    void setExportFolder(const QString &folder);
    bool exportFolderIsDefault() const { return m_exportFolder.isEmpty(); }
    // Small steps, and none so far that lines stop looking like handwriting on a page.
    static inline const QList<int> zoomSteps{80, 90, 100, 110, 125, 140};
    int writingZoom() const { return m_writingZoom; }
    // One step larger (1) or smaller (-1), or back to normal (0). False if nothing changed.
    Q_INVOKABLE bool zoomWriting(int direction);

    DataFolder journal() const;
    DataFolder boards() const;
    QString fileBackups() const { return m_root + QStringLiteral("/.backups/files"); } // of files opened from elsewhere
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
    void writingWidthChanged();
    void accentChanged();
    void startOnChanged();
    void lastChanged();
    void notesShareChanged();
    void sidesChanged();
    void sidebarOpenChanged();
    void pinnedPagesChanged();
    void journalFolderChanged();
    void boardsFolderChanged();
    void exportFolderChanged();
    void writingZoomChanged();

private:
    QSettings m_file;
    QString m_root;
    ColorMode m_colorMode = Light;
    PaperStyle m_paperStyle = Ruled;
    WritingFont m_writingFont = Handwriting;
    TextSize m_textSize = Medium;
    WritingWidth m_writingWidth = Normal;
    Accent m_accent = Rust;
    StartOn m_startOn = LastUsed;
    double m_notesShare = 0.4;
    QStringList m_writingOnly, m_drawingOnly;
    bool m_sidebarOpen = true;
    QStringList m_pinnedPages;
    QString m_lastBoard;
    QString m_journalFolder; // empty = default
    QString m_boardsFolder;
    QString m_exportFolder; // empty = documents
    int m_writingZoom = 100;
    bool m_usedExisting = false;
    QString m_notice;
};

}
