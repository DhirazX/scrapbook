#include "common/settings.h"

#include "common/foldercopy.h"
#include "board/picturestore.h"
#include "common/paths.h"
#include "journal/journalstore.h"

#include <QDate>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QMetaEnum>
#include <QStandardPaths>

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

namespace scrapbook {
namespace {

const QString kColorMode = QStringLiteral("colorMode");
const QString kPaperStyle = QStringLiteral("paperStyle");
const QString kWritingFont = QStringLiteral("writingFont");
const QString kTextSize = QStringLiteral("textSize");
const QString kWritingWidth = QStringLiteral("writingWidth");
const QString kAccent = QStringLiteral("accent");
const QString kStartOn = QStringLiteral("startOn");
const QString kNotesHidden = QStringLiteral("notesHidden"); // of older versions, for all pages at once
const QString kWritingOnly = QStringLiteral("writingOnly");
const QString kDrawingOnly = QStringLiteral("drawingOnly");
const QString kSidebarOpen = QStringLiteral("sidebarOpen");
const QString kPinnedPages = QStringLiteral("pinnedPages");
const QString kNotesShare = QStringLiteral("notesShare");
constexpr double kLeastShare = 0.2, kMostShare = 0.8, kUsualShare = 0.4;
const QString kLastBoard = QStringLiteral("lastBoard");
const QString kJournalFolder = QStringLiteral("journalFolder");
const QString kExportFolder = QStringLiteral("exportFolder");
const QString kWritingZoom = QStringLiteral("writingZoom");
const QString kBoardsFolder = QStringLiteral("boardsFolder");

// Where files wait inside the new folder until all of them are copied and checked.
constexpr const char *kStaging = ".scrapbook-copying";

enum class Kind { Journal, Boards };

// ---- the settings file

template <typename E>
E readEnum(const QSettings &file, const QString &key, E fallback)
{
    bool ok = false;
    const int value = QMetaEnum::fromType<E>().keyToValue(file.value(key).toString().toLatin1().constData(), &ok);
    return ok ? E(value) : fallback;
}

template <typename E>
bool isKnown(E value)
{
    return QMetaEnum::fromType<E>().valueToKey(value) != nullptr;
}

QString readFolder(const QSettings &file, const QString &key)
{
    const QString path = file.value(key).toString();
    return QDir::isAbsolutePath(path) ? QDir::cleanPath(path) : QString();
}

// Writes through a new object each time, because QSettings never forgets an old error.
bool persist(const QString &file, const QString &key, const QVariant &value)
{
    QSettings settings(file, QSettings::IniFormat);
    const QVariant before = settings.value(key);
    const auto put = [&](const QVariant &v) { v.isValid() ? settings.setValue(key, v) : settings.remove(key); };
    put(value);
    settings.sync();
    if (settings.status() == QSettings::NoError)
        return true;
    put(before); // or a later write would quietly carry this one along
    return false;
}

template <typename E>
void persistEnum(const QString &file, const QString &key, E value)
{
    if (!persist(file, key, QString::fromLatin1(QMetaEnum::fromType<E>().valueToKey(value))))
        qWarning() << "Could not save the settings file" << file;
}

// ---- paths

bool overlap(const fs::path &a, const fs::path &b)
{
    return contains(a, b) || contains(b, a);
}

bool isDayName(const QString &text)
{
    const QDate date = QDate::fromString(text, QStringLiteral("yyyy-MM-dd"));
    return date.isValid() && date.toString(QStringLiteral("yyyy-MM-dd")) == text;
}

// ---- copying

// Day folders or board files in `folder`. False if it exists but cannot be read.
bool listUnits(Kind kind, const fs::path &folder, std::vector<fs::path> *units)
{
    if (const Entry there = entryBehind(folder); there == Entry::None || there == Entry::Unknown)
        return there == Entry::None;
    std::vector<fs::path> names;
    if (!listFolder(folder, &names))
        return false;
    for (const fs::path &name : names) {
        const bool wanted = kind == Kind::Journal
            ? isDayName(show(name)) && entryBehind(folder / name) == Entry::Folder
            : name.extension() == ".json" && entryBehind(folder / name) == Entry::File;
        if (wanted)
            units->push_back(name);
    }
    return true;
}

// The pictures that pages show, relative to the boards folder. Also those no page shows now:
// a backup or a page in the trash may.
bool listPictures(const fs::path &folder, std::vector<fs::path> *files)
{
    const fs::path inside = "pictures";
    if (const Entry there = entryBehind(folder / inside); there == Entry::None || there == Entry::Unknown)
        return there == Entry::None;
    std::vector<fs::path> names;
    if (!listFolder(folder / inside, &names))
        return false;
    for (const fs::path &name : names) {
        if (PictureStore::validName(show(name)))
            files->push_back(inside / name);
    }
    return true;
}

// Files and links anywhere under a folder, relative to `top`. False if anything cannot be read.
bool listDeep(const fs::path &top, const fs::path &inside, std::vector<fs::path> *files)
{
    std::vector<fs::path> names;
    if (!listFolder(top / inside, &names))
        return false;
    for (const fs::path &name : names) {
        if (entryAt(top / inside / name) != Entry::Folder)
            files->push_back(inside / name);
        else if (!listDeep(top, inside / name, files))
            return false;
    }
    return true;
}

// Files anywhere under a backups folder, relative to it.
bool listBackups(const fs::path &folder, std::vector<fs::path> *files)
{
    if (const Entry there = entryBehind(folder); there == Entry::None || there == Entry::Unknown)
        return there == Entry::None;
    const bool all = listDeep(folder, {}, files);
    std::ranges::sort(*files);
    return all;
}

bool holdsEntries(Kind kind, const DataFolder &folder, const std::vector<fs::path> &units)
{
    if (kind == Kind::Journal)
        return !JournalStore(folder).dates().isEmpty();
    return std::ranges::any_of(units, [&](const fs::path &name) {
        return sizeOf(toFs(folder.entries) / name) != 0; // also if it cannot be told
    });
}

// Copies everything if needed, then calls `save`. Returns "" or a readable reason.
QString moveInto(Kind kind, const DataFolder &from, const DataFolder &to, const DataFolder &other,
                 const std::function<bool()> &save, bool *usedExisting)
{
    const fs::path source = resolved(from.entries);
    const fs::path target = resolved(to.entries);
    const fs::path sourceBackups = resolved(from.backups);
    const fs::path targetBackups = resolved(to.backups);

    for (const fs::path &mine : {target, targetBackups}) {
        if (overlap(mine, source) || overlap(mine, sourceBackups))
            return QStringLiteral("Please choose a folder that is not inside the current one, or around it.");
        if (overlap(mine, resolved(other.entries)) || overlap(mine, resolved(other.backups)))
            return kind == Kind::Journal
                ? QStringLiteral("That folder overlaps with where your boards are kept. Please choose another.")
                : QStringLiteral("That folder overlaps with where your journal is kept. Please choose another.");
    }

    const Entry there = entryBehind(target);
    const bool exists = there != Entry::None && there != Entry::Unknown;
    if (!exists && to.mustExist)
        return QStringLiteral("%1 does not exist.").arg(to.entries);
    if (exists && there != Entry::Folder)
        return QStringLiteral("%1 is not a folder.").arg(to.entries);
    if (exists && !canWriteIn(target))
        return QStringLiteral("%1 cannot be written to.").arg(to.entries);
    if (isTaken(target / kStaging))
        return QStringLiteral("An earlier copy into %1 was interrupted. Your original files are safe. "
                              "Choose another folder, or clear out that one first.").arg(to.entries);

    const auto saveFailed = QStringLiteral("Nothing was changed, because the settings file could not be saved.");
    std::vector<fs::path> already;
    if (!listUnits(kind, target, &already))
        return QStringLiteral("%1 cannot be read.").arg(to.entries);
    if (holdsEntries(kind, to, already)) {
        *usedExisting = true;
        return save() ? QString() : saveFailed;
    }

    std::vector<fs::path> units;
    std::vector<fs::path> pictures;
    std::vector<fs::path> backups;
    if (!listUnits(kind, source, &units) || (kind == Kind::Boards && !listPictures(source, &pictures)))
        return QStringLiteral("The current folder %1 cannot be read.").arg(from.entries);
    if (!listBackups(sourceBackups, &backups))
        return QStringLiteral("The current backups in %1 cannot be read.").arg(from.backups);

    const std::unique_ptr<Copier> copier = Copier::from(source);
    const auto stop = [&](const QString &why) {
        copier->undo();
        return why;
    };
    if (!copier->makeDirs(target) || !copier->startStaging(target / kStaging))
        return stop(copier->error());

    // One already there is fine only if it is an exact copy, for instance when
    // returning to a folder that was left behind earlier.
    const auto stageAll = [&](const std::vector<fs::path> &names, const fs::path &oldDir, const fs::path &newDir) {
        for (const fs::path &name : names) {
            const fs::path place = newDir / name;
            if (isTaken(place)) {
                if (sameContents(oldDir / name, place))
                    continue;
                return QStringLiteral("%1 already exists and is different. Nothing was copied.").arg(show(place));
            }
            if (!copier->makeDirs(place.parent_path()) || !copier->stage(oldDir / name, place))
                return copier->error();
        }
        return QString();
    };
    // Backups and pictures first: they do no harm on their own if we are interrupted.
    if (const QString why = stageAll(backups, sourceBackups, targetBackups); !why.isEmpty())
        return stop(why);
    if (const QString why = stageAll(pictures, source, target); !why.isEmpty())
        return stop(why);
    if (const QString why = stageAll(units, source, target); !why.isEmpty())
        return stop(why);
    if (!copier->finish())
        return stop(copier->error());
    if (!save())
        return stop(saveFailed);
    copier->removeStaging();
    return {};
}

QString change(Kind kind, const QUrl &url, const DataFolder &current, const DataFolder &standard,
               const DataFolder &other, const std::function<bool(const QString &)> &save, QString *setting, bool *usedExisting)
{
    *usedExisting = false;
    QString chosen;
    if (!url.isEmpty()) {
        if (!url.isLocalFile() || !QDir::isAbsolutePath(url.toLocalFile()))
            return QStringLiteral("Please choose a folder on this computer.");
        chosen = QDir::cleanPath(url.toLocalFile());
        // Picking the default folder by hand means the default, with its own backups folder.
        if (samePath(resolved(chosen), resolved(standard.entries)))
            chosen.clear();
    }
    const DataFolder next = chosen.isEmpty()
        ? standard : DataFolder{chosen, chosen + QStringLiteral("/.backups"), true};
    if (samePath(resolved(next.entries), resolved(current.entries)))
        return {};
    const QString why = moveInto(kind, current, next, other, [&] { return save(chosen); }, usedExisting);
    if (why.isEmpty())
        *setting = chosen;
    return why;
}

DataFolder folderFor(const QString &root, const QString &chosen, const QString &name)
{
    if (!chosen.isEmpty())
        return {chosen, QDir(chosen).filePath(QStringLiteral(".backups")), true};
    return {root + u'/' + name, root + QStringLiteral("/.backups/") + name, false};
}

}

Settings::Settings(QObject *parent) : Settings(settingsFile(), defaultRoot(), parent) {}

Settings::Settings(const QString &file, const QString &root, QObject *parent)
    : QObject(parent), m_file(file, QSettings::IniFormat), m_root(QDir::cleanPath(root)),
      m_configFile(QFileInfo(file).absolutePath() + QStringLiteral("/config.toml"))
{
    m_config = readConfig({});
    loadConfig();
    m_settle.setSingleShot(true);
    m_settle.setInterval(80);
    connect(&m_settle, &QTimer::timeout, this, [this] { loadConfig(); watchConfig(); });
    QTimer::singleShot(0, this, &Settings::watchConfig); // not before the window is up

    m_colorMode = readEnum(m_file, kColorMode, Light);
    m_paperStyle = readEnum(m_file, kPaperStyle, Ruled);
    m_writingFont = readEnum(m_file, kWritingFont, NerdFont);
    m_textSize = readEnum(m_file, kTextSize, Medium);
    m_writingWidth = readEnum(m_file, kWritingWidth, Normal);
    m_accent = readEnum(m_file, kAccent, Rust);
    m_startOn = readEnum(m_file, kStartOn, LastUsed);
    m_sidebarOpen = m_file.value(kSidebarOpen).toString() != QStringLiteral("false");
    m_pinnedPages = m_file.value(kPinnedPages).toStringList();
    m_pinnedPages.removeAll(QString());
    m_pinnedPages.removeDuplicates();
    bool isNumber = false;
    const double share = m_file.value(kNotesShare).toDouble(&isNumber);
    m_notesShare = isNumber && share >= kLeastShare && share <= kMostShare ? share : kUsualShare;
    m_lastBoard = m_file.value(kLastBoard).toString();
    m_writingOnly = m_file.value(kWritingOnly).toStringList();
    m_drawingOnly = m_file.value(kDrawingOnly).toStringList();
    if (m_file.value(kNotesHidden).toString() == QStringLiteral("true"))
        m_drawingOnly.append(m_lastBoard); // the page it was last seen on
    for (QStringList *pages : {&m_writingOnly, &m_drawingOnly}) {
        pages->removeAll(QString());
        pages->removeDuplicates();
    }
    m_drawingOnly.removeIf([this](const QString &id) { return m_writingOnly.contains(id); });
    m_journalFolder = readFolder(m_file, kJournalFolder);
    m_boardsFolder = readFolder(m_file, kBoardsFolder);
    m_exportFolder = readFolder(m_file, kExportFolder);
    if (const int zoom = m_file.value(kWritingZoom).toInt(); zoomSteps.contains(zoom))
        m_writingZoom = zoom;

    // Keep a damaged file for reference, and start a clean one with what was readable.
    // We never write an empty file, so one means its contents were lost.
    const QFileInfo info(file);
    if ((m_file.status() == QSettings::FormatError || (info.exists() && info.size() == 0))
        && QFile::rename(file, file + QStringLiteral(".damaged-")
                                   + QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz")))) {
        if (!m_journalFolder.isEmpty())
            persist(file, kJournalFolder, m_journalFolder);
        if (!m_boardsFolder.isEmpty())
            persist(file, kBoardsFolder, m_boardsFolder);
        if (!m_pinnedPages.isEmpty())
            persist(file, kPinnedPages, m_pinnedPages);
        if (!m_writingOnly.isEmpty())
            persist(file, kWritingOnly, m_writingOnly);
        if (!m_drawingOnly.isEmpty())
            persist(file, kDrawingOnly, m_drawingOnly);
        persistEnum(file, kColorMode, m_colorMode);
        persistEnum(file, kPaperStyle, m_paperStyle);
        persistEnum(file, kWritingFont, m_writingFont);
        persistEnum(file, kTextSize, m_textSize);
        persistEnum(file, kAccent, m_accent);
        persistEnum(file, kStartOn, m_startOn);
        m_notice = tr("Your settings file was damaged, so some settings may be back to their defaults. "
                      "Your journal is now read from %1. If you had chosen another folder, "
                      "pick it again in the settings.").arg(journalFolder());
    }
}

void Settings::loadConfig()
{
    const QFileInfo info(m_configFile);
    const bool exists = info.exists();
    QFile file(m_configFile);
    QByteArray text;
    QString unreadable;
    if (exists) {
        if (info.isFile() && file.open(QIODevice::ReadOnly))
            text = file.readAll();
        if (!file.isOpen() || file.error() != QFileDevice::NoError)
            unreadable = tr("it could not be read");
    }
    if (exists == m_hasConfig && text == m_configText && unreadable.isEmpty() && !m_unreadable)
        return; // something else in the folder changed
    m_hasConfig = exists;
    m_unreadable = !unreadable.isEmpty();
    m_configText = text;
    Config next = readConfig(text);
    if (!unreadable.isEmpty()) {
        next.broken = true;
        next.problems = {unreadable};
    }
    if (next.broken) // half way through an edit, say: keep what worked
        m_config.problems = next.problems;
    else
        m_config = next;
    emit configChanged();
    emit colorModeChanged();
    emit paperStyleChanged();
    emit writingFontChanged();
    emit textSizeChanged();
    emit writingWidthChanged();
    emit accentChanged();
    emit startOnChanged();
}

// The folder too, since most editors, and Nix, put a new file in the place of the old one.
void Settings::watchConfig()
{
    if (!m_watcher) {
        m_watcher = new QFileSystemWatcher(this);
        connect(m_watcher, &QFileSystemWatcher::fileChanged, &m_settle, qOverload<>(&QTimer::start));
        connect(m_watcher, &QFileSystemWatcher::directoryChanged, &m_settle, qOverload<>(&QTimer::start));
    }
    // Until the folder is there, the one it will appear in.
    QString folder = QFileInfo(m_configFile).path();
    while (!QFileInfo(folder).isDir() && QFileInfo(folder).path() != folder)
        folder = QFileInfo(folder).path();
    if (m_watcher->directories() != QStringList{folder}) {
        if (!m_watcher->directories().isEmpty())
            m_watcher->removePaths(m_watcher->directories());
        m_watcher->addPath(folder);
    }
    // Anew each time: the same name may now be a link to another file.
    if (!m_watcher->files().isEmpty())
        m_watcher->removePaths(m_watcher->files());
    if (QFileInfo(m_configFile).isReadable()) // the folder tells when that changes
        m_watcher->addPath(m_configFile);
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS) // a link does not tell there when the file it leads to changes
    if (const QString real = QFileInfo(m_configFile).canonicalFilePath(); !real.isEmpty() && !m_watcher->files().contains(real))
        m_watcher->addPath(real);
#endif
}

QString Settings::configProblem() const
{
    const QStringList &all = m_config.problems;
    if (all.isEmpty())
        return {};
    const QString first = QStringLiteral("config.toml, ") + all.first();
    return all.size() == 1 ? first : tr("%1 (and %2 more)").arg(first).arg(all.size() - 1);
}

QStringList Settings::fixed() const
{
    QStringList names = m_config.choices.keys();
    if (!m_config.font.isEmpty())
        names.append(kWritingFont);
    if (m_config.size > 0)
        names.append(kTextSize);
    if (m_config.width > 0)
        names.append(kWritingWidth);
    return names;
}

QString Settings::createConfig()
{
    QFile file(m_configFile);
    const QByteArray text = configTemplate();
    if (!QDir().mkpath(QFileInfo(m_configFile).path()) || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return tr("%1 could not be made: %2").arg(m_configFile, file.exists() ? tr("it is there already") : file.errorString());
    if (file.write(text) != text.size() || !file.flush()) {
        const QString why = file.errorString();
        file.remove(); // ours, made just now
        return tr("%1 could not be made: %2").arg(m_configFile, why);
    }
    file.close();
    loadConfig();
    watchConfig();
    return {};
}

void Settings::setColorMode(ColorMode mode)
{
    if (isFixed(kColorMode) || m_colorMode == mode || !isKnown(mode))
        return;
    m_colorMode = mode;
    persistEnum(m_file.fileName(), kColorMode, mode);
    emit colorModeChanged();
}

void Settings::setPaperStyle(PaperStyle style)
{
    if (isFixed(kPaperStyle) || m_paperStyle == style || !isKnown(style))
        return;
    m_paperStyle = style;
    persistEnum(m_file.fileName(), kPaperStyle, style);
    emit paperStyleChanged();
}

void Settings::setWritingFont(WritingFont font)
{
    if (isFixed(kWritingFont) || m_writingFont == font || !isKnown(font))
        return;
    m_writingFont = font;
    persistEnum(m_file.fileName(), kWritingFont, font);
    emit writingFontChanged();
}

void Settings::setTextSize(TextSize size)
{
    if (isFixed(kTextSize) || m_textSize == size || !isKnown(size))
        return;
    m_textSize = size;
    persistEnum(m_file.fileName(), kTextSize, size);
    emit textSizeChanged();
}

void Settings::setWritingWidth(WritingWidth width)
{
    if (isFixed(kWritingWidth) || m_writingWidth == width || !isKnown(width))
        return;
    m_writingWidth = width;
    persistEnum(m_file.fileName(), kWritingWidth, width);
    emit writingWidthChanged();
}

void Settings::setAccent(Accent accent)
{
    if (isFixed(kAccent) || m_accent == accent || !isKnown(accent))
        return;
    m_accent = accent;
    persistEnum(m_file.fileName(), kAccent, accent);
    emit accentChanged();
}

void Settings::setStartOn(StartOn start)
{
    if (isFixed(kStartOn) || m_startOn == start || !isKnown(start))
        return;
    m_startOn = start;
    persistEnum(m_file.fileName(), kStartOn, start);
    emit startOnChanged();
}

void Settings::setNotesShare(double share)
{
    if (!(share >= kLeastShare)) // also catches what is not a number
        share = kLeastShare;
    share = std::min(share, kMostShare);
    if (m_notesShare == share)
        return;
    m_notesShare = share;
    persist(m_file.fileName(), kNotesShare, share);
    emit notesShareChanged();
}

Settings::Sides Settings::sidesOf(const QString &page) const
{
    return m_writingOnly.contains(page) ? WritingOnly : m_drawingOnly.contains(page) ? DrawingOnly : Both;
}

void Settings::setSides(const QString &page, Sides sides)
{
    if (page.isEmpty() || sidesOf(page) == sides)
        return;
    m_writingOnly.removeAll(page);
    m_drawingOnly.removeAll(page);
    if (sides == WritingOnly)
        m_writingOnly.append(page);
    else if (sides == DrawingOnly)
        m_drawingOnly.append(page);
    const auto kept = [](const QStringList &pages) { return pages.isEmpty() ? QVariant() : QVariant(pages); };
    persist(m_file.fileName(), kWritingOnly, kept(m_writingOnly));
    persist(m_file.fileName(), kDrawingOnly, kept(m_drawingOnly));
    if (m_file.contains(kNotesHidden))
        persist(m_file.fileName(), kNotesHidden, QVariant());
    emit sidesChanged();
}

void Settings::setSidebarOpen(bool open)
{
    if (m_sidebarOpen == open)
        return;
    m_sidebarOpen = open;
    persist(m_file.fileName(), kSidebarOpen, open);
    emit sidebarOpenChanged();
}

QString Settings::setPinned(const QString &id, bool pinned)
{
    if (id.isEmpty() || m_pinnedPages.contains(id) == pinned)
        return {};
    QStringList next = m_pinnedPages;
    if (pinned)
        next.append(id);
    else
        next.removeAll(id);
    if (!persist(m_file.fileName(), kPinnedPages, next.isEmpty() ? QVariant() : QVariant(next)))
        return tr("The pin could not be changed, because the settings file could not be saved.");
    m_pinnedPages = next;
    emit pinnedPagesChanged();
    return {};
}

void Settings::setLastBoard(const QString &id)
{
    if (m_lastBoard == id)
        return;
    m_lastBoard = id;
    persist(m_file.fileName(), kLastBoard, id);
    emit lastChanged();
}

QString Settings::exportFolder() const
{
    if (!m_exportFolder.isEmpty())
        return m_exportFolder;
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return documents.isEmpty() ? QDir::homePath() : documents;
}

void Settings::setExportFolder(const QString &folder)
{
    if (!QDir::isAbsolutePath(folder) || folder == exportFolder())
        return;
    m_exportFolder = QDir::cleanPath(folder);
    persist(m_file.fileName(), kExportFolder, m_exportFolder);
    emit exportFolderChanged();
}

bool Settings::zoomWriting(int direction)
{
    const qsizetype at = zoomSteps.indexOf(m_writingZoom);
    const int next = direction == 0 ? 100 : zoomSteps[qBound(0, at + direction, zoomSteps.size() - 1)];
    if (next == m_writingZoom)
        return false;
    m_writingZoom = next;
    persist(m_file.fileName(), kWritingZoom, next);
    emit writingZoomChanged();
    return true;
}

DataFolder Settings::journal() const
{
    return folderFor(m_root, m_journalFolder, QStringLiteral("journal"));
}

DataFolder Settings::boards() const
{
    return folderFor(m_root, m_boardsFolder, QStringLiteral("boards"));
}

QString Settings::changeJournalFolder(const QUrl &folder)
{
    const DataFolder before = journal();
    const QString why = change(Kind::Journal, folder, before, folderFor(m_root, {}, QStringLiteral("journal")), boards(),
        [this](const QString &chosen) {
            return persist(m_file.fileName(), kJournalFolder, QVariant(chosen));
        }, &m_journalFolder, &m_usedExisting);
    if (journal() != before)
        emit journalFolderChanged();
    return why;
}

QString Settings::changeBoardsFolder(const QUrl &folder)
{
    const DataFolder before = boards();
    const QString why = change(Kind::Boards, folder, before, folderFor(m_root, {}, QStringLiteral("boards")), journal(),
        [this](const QString &chosen) {
            return persist(m_file.fileName(), kBoardsFolder, QVariant(chosen));
        }, &m_boardsFolder, &m_usedExisting);
    if (boards() != before)
        emit boardsFolderChanged();
    return why;
}

}
