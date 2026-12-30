#include "onsystem.h"

#include "common/config.h"
#include "common/paths.h"
#include "common/settings.h"
#include "journal/journalstore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QProcess>
#include <QTest>
#include <QThread>

#ifndef Q_OS_WIN
#include <csignal>
#include <fcntl.h>
#include <sys/resource.h>
#endif

using namespace scrapbook;

namespace {

void put(const QString &path, const QByteArray &data)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
    file.close();
    // An old, odd time, so that a lost modification time shows up.
#ifdef Q_OS_WIN
    static int writes = 0; // Qt sees a change there only by the time, so never the same one twice
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch((1'600'000'000 + path.size()) * 1000 + 123 + writes++ * 60'000), QFileDevice::FileModificationTime));
#else
    const timespec times[2] = {{1'600'000'000, 0}, {1'600'000'000 + path.size(), 123'000'000}};
    QCOMPARE(::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), times, 0), 0);
#endif
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<none>");
}

// Every path with its type, mode, mtime and contents.
QStringList snapshot(const QString &dir)
{
    QStringList all;
    QDirIterator it(dir, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
#ifdef Q_OS_WIN
        const QFileInfo info(path);
        const QByteArray what = info.isSymLink() ? "link " + info.readSymLink().toUtf8() : info.isDir() ? QByteArray("folder")
            : QCryptographicHash::hash(contents(path), QCryptographicHash::Sha256).toHex();
        all << QStringLiteral("%1 %2 %3 %4").arg(path.mid(dir.size())).arg(info.isHidden() ? 1 : 0)
                   .arg(info.isSymLink() ? 0 : info.lastModified().toMSecsSinceEpoch()).arg(QString::fromUtf8(what));
#else
        struct stat info{};
        ::lstat(QFile::encodeName(path).constData(), &info);
        QByteArray what = "folder";
        if (S_ISLNK(info.st_mode))
            what = "link " + QFileInfo(path).readSymLink().toUtf8();
        else if (S_ISREG(info.st_mode))
            what = QCryptographicHash::hash(contents(path), QCryptographicHash::Sha256).toHex();
#ifdef Q_OS_MACOS
        const timespec changed = info.st_mtimespec;
#else
        const timespec changed = info.st_mtim;
#endif
        all << QStringLiteral("%1 %2 %3.%4 %5").arg(path.mid(dir.size()), QString::number(info.st_mode, 8))
                   .arg(changed.tv_sec).arg(changed.tv_nsec).arg(QString::fromUtf8(what));
#endif
    }
    all.sort();
    return all;
}

}

class TestSettings : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Settings> m_settings;

    QString at(const QString &name) const { return m_dir->filePath(name); }
    QString file() const { return at("config/settings.ini"); }
    QString root() const { return at("root"); }
    void open() { m_settings = std::make_unique<Settings>(file(), root()); }
    QString change(const QString &folder) { return m_settings->changeJournalFolder(QUrl::fromLocalFile(folder)); }
    QString storedJournal() const { return Settings(file(), root()).journalFolder(); }

    void fillJournal()
    {
        put(root() + "/journal/2026-12-20/entry.md", "sunday");
        put(root() + "/journal/2026-12-21/entry.md", "आज 🌧️");
        put(root() + "/journal/2026-12-21/photo.jpg", QByteArray(200'000, '\x07'));
        put(root() + "/journal/2026-12-21/more/deep.txt", "deep");
        put(root() + "/journal/2026-12-22/entry.md", "");
        put(root() + "/.backups/journal/2026-12-20/entry.md.20261220T100000000Z-000.bak", "older");
        put(root() + "/boards/a.json", "{}");
    }
    // What must be true after any failure.
    void nothingHappened(const QString &why, const QString &target, const QStringList &rootBefore, const QStringList &targetBefore)
    {
        QVERIFY(!why.isEmpty());
        QVERIFY(m_settings->journalFolderIsDefault());
        QCOMPARE(m_settings->journalFolder(), root() + "/journal");
        QCOMPARE(storedJournal(), root() + "/journal");
        QCOMPARE(snapshot(root()), rootBefore);
        QCOMPARE(snapshot(target), targetBefore);
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        open();
    }

    void defaults()
    {
        QCOMPARE(m_settings->colorMode(), Settings::Light);
        QCOMPARE(m_settings->paperStyle(), Settings::Ruled);
        QCOMPARE(m_settings->writingFont(), Settings::NerdFont);
        QCOMPARE(m_settings->textSize(), Settings::Medium);
        QCOMPARE(m_settings->accent(), Settings::Rust);
        QCOMPARE(m_settings->journal(), (DataFolder{root() + "/journal", root() + "/.backups/journal", false}));
        QCOMPARE(m_settings->boards(), (DataFolder{root() + "/boards", root() + "/.backups/boards", false}));
        QVERIFY(QDir(m_dir->path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }

    void existingEntriesAreFound()
    {
        fillJournal();
        const auto before = snapshot(root());
        JournalStore store(m_settings->journal());
        QCOMPARE(store.dates(), (QList<QDate>{QDate(2026, 12, 20), QDate(2026, 12, 21)}));
        QCOMPARE(store.load(QDate(2026, 12, 20)).text, QStringLiteral("sunday"));
        QCOMPARE(snapshot(root()), before);
    }

    void valuesAreKept()
    {
        QSignalSpy spy(m_settings.get(), &Settings::paperStyleChanged);
        m_settings->setColorMode(Settings::Dark);
        m_settings->setPaperStyle(Settings::Grid);
        m_settings->setPaperStyle(Settings::Grid);
        QSignalSpy fontSpy(m_settings.get(), &Settings::writingFontChanged);
        m_settings->setWritingFont(Settings::Serif);
        m_settings->setWritingFont(Settings::Serif);
        QCOMPARE(fontSpy.count(), 1);
        m_settings->setTextSize(Settings::Large);
        m_settings->setAccent(Settings::Plum);
        QCOMPARE(spy.count(), 1);
        open();
        QCOMPARE(m_settings->colorMode(), Settings::Dark);
        QCOMPARE(m_settings->paperStyle(), Settings::Grid);
        QCOMPARE(m_settings->writingFont(), Settings::Serif);
        QCOMPARE(m_settings->textSize(), Settings::Large);
        QCOMPARE(m_settings->accent(), Settings::Plum);
        m_settings->setWritingFont(Settings::WritingFont(42));
        QCOMPARE(m_settings->writingFont(), Settings::Serif);
        m_settings->setAccent(Settings::Accent(42));
        QCOMPARE(m_settings->accent(), Settings::Plum);
    }

    void writingZoomGoesInStepsAndStops()
    {
        QCOMPARE(m_settings->writingZoom(), 100);
        QVERIFY(m_settings->zoomWriting(1));
        open();
        QCOMPARE(m_settings->writingZoom(), 110);
        while (m_settings->zoomWriting(1)) {}
        QCOMPARE(m_settings->writingZoom(), 140);
        while (m_settings->zoomWriting(-1)) {}
        QCOMPARE(m_settings->writingZoom(), 80);
        QVERIFY(m_settings->zoomWriting(0));
        QCOMPARE(m_settings->writingZoom(), 100);
        QVERIFY(!m_settings->zoomWriting(0));
    }

    void exportFolderIsKept()
    {
        QVERIFY(m_settings->exportFolderIsDefault());
        QVERIFY(QDir::isAbsolutePath(m_settings->exportFolder()));
        m_settings->setExportFolder("not/absolute");
        QVERIFY(m_settings->exportFolderIsDefault());
        m_settings->setExportFolder(QDir::rootPath() + "tmp/somewhere/");
        open();
        QCOMPARE(m_settings->exportFolder(), QDir::rootPath() + "tmp/somewhere");
    }

    void sidebarAndPinsAreKept()
    {
        QVERIFY(m_settings->sidebarOpen()); // on the very first run
        QVERIFY(m_settings->pinnedPages().isEmpty());
        QSignalSpy spy(m_settings.get(), &Settings::pinnedPagesChanged);
        m_settings->setSidebarOpen(false);
        QCOMPARE(m_settings->setPinned("a, b", true), QString()); // one, whatever is in it
        open();
        QVERIFY(!m_settings->sidebarOpen());
        QCOMPARE(m_settings->pinnedPages(), QStringList{"a, b"});
        QCOMPARE(m_settings->setPinned("c", true), QString());
        QCOMPARE(m_settings->setPinned("c", true), QString());
        QCOMPARE(m_settings->setPinned("", true), QString());
        open();
        QCOMPARE(m_settings->pinnedPages(), (QStringList{"a, b", "c"}));
        m_settings->setPinned("a, b", false);
        m_settings->setPinned("c", false);
        open();
        QVERIFY(m_settings->pinnedPages().isEmpty());
    }

    void eachPageKeepsItsSides()
    {
        QSignalSpy spy(m_settings.get(), &Settings::sidesChanged);
        m_settings->setSides("a, b", Settings::WritingOnly);
        m_settings->setSides("c", Settings::DrawingOnly);
        m_settings->setSides("c", Settings::DrawingOnly);
        m_settings->setSides("", Settings::DrawingOnly);
        QCOMPARE(spy.count(), 2);
        open();
        QCOMPARE(m_settings->sidesOf("a, b"), Settings::WritingOnly);
        QCOMPARE(m_settings->sidesOf("c"), Settings::DrawingOnly);
        QCOMPARE(m_settings->sidesOf("d"), Settings::Both);
        m_settings->setSides("c", Settings::WritingOnly); // never both
        m_settings->setSides("a, b", Settings::Both);
        open();
        QCOMPARE(m_settings->writingOnly(), QStringList{"c"});
        QVERIFY(m_settings->drawingOnly().isEmpty());
    }

    void hiddenWritingOfOlderVersions()
    {
        put(file(), "[General]\nnotesHidden=true\nlastBoard=p\n");
        open();
        QCOMPARE(m_settings->drawingOnly(), QStringList{"p"});
        m_settings->setSides("p", Settings::Both);
        open(); // and does not come back
        QCOMPARE(m_settings->sidesOf("p"), Settings::Both);
    }

    void pinsSurviveADamagedFile()
    {
        put(file(), "[General]\npinnedPages=a, b, a\n\x01\x02 nonsense \xff\n");
        open();
        QCOMPARE(m_settings->pinnedPages(), (QStringList{"a", "b"}));
        m_settings->setSidebarOpen(false);
        open();
        QCOMPARE(m_settings->pinnedPages(), (QStringList{"a", "b"}));
    }

    void aPinThatCannotBeSavedIsRefused()
    {
        NEEDS_RIGHTS();
        QCOMPARE(m_settings->setPinned("a", true), QString());
        QSignalSpy spy(m_settings.get(), &Settings::pinnedPagesChanged);
        onsystem::Closed one(file()), all(at("config"));
        QVERIFY(one.worked() && all.worked());
        const QString add = m_settings->setPinned("b", true), drop = m_settings->setPinned("a", false);
        all.open();
        one.open();
        QVERIFY(!add.isEmpty());
        QVERIFY(!drop.isEmpty());
        QCOMPARE(spy.count(), 0);
        QCOMPARE(m_settings->pinnedPages(), QStringList{"a"});
        open();
        QCOMPARE(m_settings->pinnedPages(), QStringList{"a"});
    }

    void unknownValuesFallBack()
    {
        put(file(), "[General]\ncolorMode=Neon\npaperStyle=99\nwritingFont=Comic Sans\ntextSize=Large\njournalFolder=not/absolute\n");
        open();
        QCOMPARE(m_settings->colorMode(), Settings::Light);
        QCOMPARE(m_settings->paperStyle(), Settings::Ruled);
        QCOMPARE(m_settings->writingFont(), Settings::NerdFont);
        QCOMPARE(m_settings->textSize(), Settings::Large);
        QVERIFY(m_settings->journalFolderIsDefault());
    }

    void damagedFileKeepsWhatIsReadable()
    {
        const QByteArray garbage = "[General]\njournalFolder=/some/where\n\x01\x02 nonsense \xff\naccent=Moss\nwritingFont=NerdFont\n";
        put(file(), garbage);
        open();
        QCOMPARE(m_settings->journalFolder(), QStringLiteral("/some/where"));
        m_settings->setPaperStyle(Settings::Dotted);
        open();
        QCOMPARE(m_settings->journalFolder(), QStringLiteral("/some/where"));
        QCOMPARE(m_settings->accent(), Settings::Moss);
        QCOMPARE(m_settings->writingFont(), Settings::NerdFont);
        QCOMPARE(m_settings->paperStyle(), Settings::Dotted);
        const QStringList kept = QDir(at("config")).entryList({"*.damaged-*"}, QDir::Files);
        QCOMPARE(kept.size(), 1);
        QCOMPARE(contents(at("config/") + kept[0]), garbage);
    }

    void copiesEverythingAndLeavesTheOldFolder()
    {
        fillJournal();
        put(at("new/holiday.txt"), "not ours");
        const auto before = snapshot(root());
        QSignalSpy spy(m_settings.get(), &Settings::journalFolderChanged);
        QCOMPARE(change(at("new")), QString());
        QCOMPARE(spy.count(), 1);
        QCOMPARE(m_settings->journal(), (DataFolder{at("new"), at("new/.backups"), true}));
        QVERIFY(!m_settings->journalFolderIsDefault());
        QCOMPARE(storedJournal(), at("new"));
        QCOMPARE(snapshot(root()), before);

        // The copy matches in contents and times, day folder by day folder.
        for (const char *day : {"2026-12-20", "2026-12-21", "2026-12-22"})
            QCOMPARE(snapshot(at("new/") + day), snapshot(root() + "/journal/" + day));
        QCOMPARE(contents(at("new/.backups/2026-12-20/entry.md.20261220T100000000Z-000.bak")), QByteArray("older"));
        QCOMPARE(contents(at("new/holiday.txt")), QByteArray("not ours"));
        QCOMPARE(QDir(at("new")).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                 (QStringList{".backups", "2026-12-20", "2026-12-21", "2026-12-22", "holiday.txt"}));

        JournalStore store(m_settings->journal());
        const auto e = store.load(QDate(2026, 12, 21));
        QCOMPARE(e.text, QStringLiteral("आज 🌧️"));
        QCOMPARE(store.save(QDate(2026, 12, 21), "edited", e.fingerprint).status, WriteResult::Saved);
        QCOMPARE(snapshot(root()), before);
    }

    void usesAFolderThatHasEntriesWithoutMerging()
    {
        fillJournal();
        put(at("new/2025-01-01/entry.md"), "already here");
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        QCOMPARE(change(at("new")), QString());
        QCOMPARE(snapshot(root()), before);
        QCOMPARE(snapshot(at("new")), there);
        QCOMPARE(JournalStore(m_settings->journal()).dates(), QList<QDate>{QDate(2025, 1, 1)});

        // And back to the default, which still holds the old entries.
        QCOMPARE(m_settings->changeJournalFolder(QUrl()), QString());
        QVERIFY(m_settings->journalFolderIsDefault());
        QCOMPARE(snapshot(root()), before);
        QCOMPARE(snapshot(at("new")), there);
    }

    void pickingTheDefaultByHandIsTheDefault()
    {
        fillJournal();
        QVERIFY(QDir().mkpath(at("new")));
        QCOMPARE(change(at("new")), QString());
        QCOMPARE(change(root() + "/journal/"), QString());
        QVERIFY(m_settings->journalFolderIsDefault());
        QCOMPARE(m_settings->journal().backups, root() + "/.backups/journal");
        QCOMPARE(storedJournal(), root() + "/journal");
    }

    void returningToADefaultWithOnlyBlankLeftovers()
    {
        put(root() + "/journal/2026-12-22/entry.md", "");
        QVERIFY(QDir().mkpath(at("new")));
        QCOMPARE(change(at("new")), QString());
        put(at("new/2026-12-23/entry.md"), "written later");
        QCOMPARE(m_settings->changeJournalFolder({}), QString());
        QCOMPARE(contents(root() + "/journal/2026-12-23/entry.md"), QByteArray("written later"));
        QCOMPARE(contents(at("new/2026-12-23/entry.md")), QByteArray("written later"));
    }

    void createsTheDefaultPrivately()
    {
        put(at("new/2026-12-23/entry.md"), "");
        QCOMPARE(change(at("new")), QString());
        put(at("new/2026-12-23/entry.md"), "words");
        QVERIFY(!QFileInfo::exists(root()));
        QCOMPARE(m_settings->changeJournalFolder({}), QString());
        QCOMPARE(contents(root() + "/journal/2026-12-23/entry.md"), QByteArray("words"));
#ifndef Q_OS_WIN // there it inherits the rights of the user's own folder
        struct stat info{};
        QCOMPARE(::stat(QFile::encodeName(root()).constData(), &info), 0);
        QCOMPARE(int(info.st_mode & 0777), 0700);
#endif
    }

    void sameFolderChangesNothing()
    {
        NEEDS_LINKS(m_dir->path());
        fillJournal();
        QVERIFY(onsystem::makeLink(root() + "/journal", at("alias")));
        const auto before = snapshot(m_dir->path());
        QSignalSpy spy(m_settings.get(), &Settings::journalFolderChanged);
        QCOMPARE(m_settings->changeJournalFolder({}), QString());
        QCOMPARE(change(root() + "/journal"), QString());
        QCOMPARE(change(at("alias")), QString());
        QCOMPARE(spy.count(), 0);
        QCOMPARE(snapshot(m_dir->path()), before);
    }

    void refusedFolders_data()
    {
        QTest::addColumn<QUrl>("url");
        QTest::newRow("web") << QUrl("https://example.com/x");
        QTest::newRow("relative") << QUrl("some/folder");
        for (const char *name : {"root", "root/journal/2026-12-20", "root/boards", "root/boards/sub", "root/.backups",
                                 "root/.backups/journal", "root/.backups/boards", "link-inside", "link-to-boards",
                                 "file", "absent", ""})
            QTest::newRow(*name ? name : "parent of everything") << QUrl("test:" + QString(name));
    }
    void refusedFolders()
    {
        QFETCH(QUrl, url);
        NEEDS_LINKS(m_dir->path());
        fillJournal();
        QVERIFY(QDir().mkpath(root() + "/boards/sub"));
        QVERIFY(QDir().mkpath(root() + "/.backups/boards"));
        put(at("file"), "a file");
        QVERIFY(onsystem::makeLink(root() + "/journal/2026-12-20", at("link-inside")));
        QVERIFY(onsystem::makeLink(root() + "/boards", at("link-to-boards")));
        if (url.scheme() == "test")
            url = QUrl::fromLocalFile(at(url.path()));
        const auto before = snapshot(m_dir->path());
        const QString why = m_settings->changeJournalFolder(url);
        QVERIFY(!why.isEmpty());
        QVERIFY(m_settings->journalFolderIsDefault());
        QCOMPARE(snapshot(m_dir->path()), before);
    }

    void journalAndBoardsStayApart()
    {
        fillJournal();
        QVERIFY(QDir().mkpath(at("shared/inner")));
        QCOMPARE(change(at("shared")), QString());
        QVERIFY(!m_settings->changeBoardsFolder(QUrl::fromLocalFile(at("shared"))).isEmpty());
        QVERIFY(!m_settings->changeBoardsFolder(QUrl::fromLocalFile(at("shared/inner"))).isEmpty());
        QVERIFY(!m_settings->changeBoardsFolder(QUrl::fromLocalFile(at("shared/.backups"))).isEmpty());
        QVERIFY(m_settings->boardsFolderIsDefault());
    }

    void unwritableTarget()
    {
        NEEDS_RIGHTS();
        fillJournal();
        QVERIFY(QDir().mkpath(at("new")));
        const onsystem::Closed closed(at("new"));
        QVERIFY(closed.worked());
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        nothingHappened(change(at("new")), at("new"), before, there);
    }

    void unreadableEntryStopsHalfway_data()
    {
        QTest::addColumn<QString>("path");
        QTest::newRow("last entry") << "/journal/2026-12-22/entry.md";
        QTest::newRow("folder inside a day") << "/journal/2026-12-21/more";
        QTest::newRow("backup") << "/.backups/journal/2026-12-20/entry.md.20261220T100000000Z-000.bak";
        QTest::newRow("backup folder") << "/.backups/journal/2026-12-20";
        QTest::newRow("whole journal") << "/journal";
    }
    void unreadableEntryStopsHalfway()
    {
        NEEDS_RIGHTS();
        QFETCH(QString, path);
        fillJournal();
        put(at("new/holiday.txt"), "not ours");
        const QString locked = root() + path;
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        onsystem::Closed closed(locked, onsystem::Closed::Entirely);
        QVERIFY(closed.worked());
        const QString why = change(at("new"));
        closed.open();
        nothingHappened(why, at("new"), before, there);
    }

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    // The drive does not tell A from a, so neither may we.
    void otherLettersAreTheSameFolder()
    {
        fillJournal();
        if (!QFileInfo::exists(at("ROOT")))
            QSKIP("this disk tells upper from lower case");
        const auto before = snapshot(m_dir->path());
        QCOMPARE(change(at("ROOT/Journal")), QString());
        QVERIFY(m_settings->journalFolderIsDefault());
        QVERIFY(!change(at("ROOT/JOURNAL/2026-12-20")).isEmpty());
        QVERIFY(!change(at("Root/BOARDS")).isEmpty());
        QCOMPARE(snapshot(m_dir->path()), before);
    }
#endif
#ifdef Q_OS_MACOS
    // Finder leaves files behind in every folder it shows; they are neither ours nor in the way.
    void findersFilesDoNotMatter()
    {
        fillJournal();
        for (const char *place : {"/journal/", "/journal/2026-12-21/", "/.backups/", "/.backups/journal/", "/.backups/journal/2026-12-20/"})
            put(root() + place + ".DS_Store", "old");
        put(at("new/.DS_Store"), "new");
        put(at("new/.backups/.DS_Store"), "new");
        put(at("new/.backups/2026-12-20/.DS_Store"), "new");
        QCOMPARE(change(at("new")), QString());
        QCOMPARE(contents(at("new/2026-12-20/entry.md")), QByteArray("sunday"));
        QCOMPARE(contents(at("new/.DS_Store")), QByteArray("new"));
        QVERIFY(!QFileInfo::exists(at("new/2026-12-21/.DS_Store")));
        QCOMPARE(m_settings->changeJournalFolder({}), QString()); // and back
    }
#endif
#ifdef Q_OS_WIN
    void longPaths()
    {
        fillJournal();
        const QString deep = at("new/" + QString(100, u'x') + "/" + QString(100, u'y') + "/" + QString(100, u'z'));
        QVERIFY(QDir().mkpath(deep));
        QCOMPARE(change(deep), QString());
        QCOMPARE(contents(deep + "/2026-12-21/more/deep.txt"), QByteArray("deep"));
        QCOMPARE(contents(deep + "/2026-12-21/entry.md"), QByteArray("आज 🌧️"));
    }
    // Any account may make junctions, and QFile takes them for folders.
    void junctions()
    {
        const auto junction = [](const QString &target, const QString &link) {
            QProcess cmd;
            cmd.start("cmd", {"/c", "mklink", "/J", QDir::toNativeSeparators(link), QDir::toNativeSeparators(target)});
            return cmd.waitForFinished() && cmd.exitCode() == 0 && QFileInfo(link).isJunction();
        };
        fillJournal();
        put(root() + "/boards/a.json", "{}");
        put(at("outside/pic.jpg"), "picture");
        if (!junction(at("outside"), root() + "/journal/2026-12-20/photos"))
            QSKIP("this system cannot make junctions");
        QVERIFY(junction(root() + "/boards", at("to-boards")));
        const auto before = snapshot(root()), outside = snapshot(at("outside"));
        QVERIFY(!change(at("to-boards")).isEmpty()); // the same folder by another name

        // Failing at the end removes the new junction, and nothing behind it.
        const HANDLE held = ::CreateFileW(QDir::toNativeSeparators(root() + "/journal/2026-12-22/entry.md").toStdWString().c_str(),
                                          GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        QVERIFY(QDir().mkpath(at("new")));
        const QString failed = change(at("new"));
        ::CloseHandle(held);
        QVERIFY(!failed.isEmpty());
        QCOMPARE(snapshot(at("new")), QStringList());
        QCOMPARE(snapshot(at("outside")), outside);

        const QString why = change(at("new"));
        QCOMPARE(snapshot(root()), before);
        QCOMPARE(snapshot(at("outside")), outside);
        if (!why.isEmpty()) { // only some accounts may make the link in the copy
            QCOMPARE(snapshot(at("new")), QStringList());
            return;
        }
        QCOMPARE(QFileInfo(at("new/2026-12-20/photos")).canonicalFilePath(), QFileInfo(at("outside")).canonicalFilePath());
    }
    // A scanner looks at the new files for a moment.
    void aBusyFileIsWaitedFor()
    {
        fillJournal();
        QVERIFY(QDir().mkpath(at("new")));
        const std::wstring entry = QDir::toNativeSeparators(root() + "/journal/2026-12-20/entry.md").toStdWString();
        const HANDLE held = ::CreateFileW(entry.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        const std::unique_ptr<QThread> later(QThread::create([held] { QThread::msleep(150); ::CloseHandle(held); }));
        later->start();
        const QString why = change(at("new"));
        later->wait();
        QCOMPARE(why, QString());
        QCOMPARE(contents(at("new/2026-12-20/entry.md")), QByteArray("sunday"));
    }
#endif
    void diskErrorHalfway()
    {
        fillJournal();
        put(at("new/holiday.txt"), "not ours");
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
#ifdef Q_OS_WIN
        // Another program keeps the big file to itself; the small ones before it can be copied.
        const HANDLE photo = ::CreateFileW(QDir::toNativeSeparators(root() + "/journal/2026-12-21/photo.jpg").toStdWString().c_str(),
                                           GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        QVERIFY(photo != INVALID_HANDLE_VALUE);
        const QString why = change(at("new"));
        ::CloseHandle(photo);
#else
        // Big files fail to write, as on a full disk; the small ones before them succeed.
        ::signal(SIGXFSZ, SIG_IGN);
        rlimit old{};
        ::getrlimit(RLIMIT_FSIZE, &old);
        rlimit small{100'000, old.rlim_max};
        QCOMPARE(::setrlimit(RLIMIT_FSIZE, &small), 0);
        const QString why = change(at("new"));
        ::setrlimit(RLIMIT_FSIZE, &old);
#endif
        nothingHappened(why, at("new"), before, there);
        // And it works once there is room.
        QCOMPARE(change(at("new")), QString());
    }

    void settingsFileCannotBeSaved()
    {
        NEEDS_RIGHTS();
        fillJournal();
        m_settings->setAccent(Settings::Moss);
        QVERIFY(QDir().mkpath(at("new")));
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        onsystem::Closed one(file()), all(at("config"));
        QVERIFY(one.worked() && all.worked());
        QSignalSpy spy(m_settings.get(), &Settings::journalFolderChanged);
        const QString why = change(at("new"));
        // Using a folder that already has entries must fail in the same way.
        put(at("full/2025-01-01/entry.md"), "x");
        const QString whyFull = change(at("full"));
        all.open();
        one.open();
        nothingHappened(why, at("new"), before, there);
        QVERIFY(!whyFull.isEmpty());
        QCOMPARE(spy.count(), 0);
        // A later, unrelated save must not carry the refused folder along.
        m_settings->setAccent(Settings::Ocean);
        QCOMPARE(storedJournal(), root() + "/journal");
        QCOMPARE(change(at("new")), QString());
    }

    void collidingDayFolder()
    {
        fillJournal();
        put(at("new/2026-12-21/notes.txt"), "someone else's");
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        nothingHappened(change(at("new")), at("new"), before, there);
        QCOMPARE(contents(at("new/2026-12-21/notes.txt")), QByteArray("someone else's"));
    }

    void interruptedCopyIsNotMistakenForAJournal()
    {
        fillJournal();
        put(at("new/.scrapbook-copying/0/entry.md"), "partial");
        put(at("new/2026-12-20/entry.md"), "sunday");
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        const QString why = change(at("new"));
        QVERIFY(why.contains("interrupted"));
        nothingHappened(why, at("new"), before, there);
    }

    void missingOldFolder()
    {
        fillJournal();
        QVERIFY(QDir().mkpath(at("usb")));
        QVERIFY(QDir().mkpath(at("new")));
        QCOMPARE(change(at("usb")), QString());
        QVERIFY(QDir().rename(at("usb"), at("unplugged")));
        open();
        const auto e = JournalStore(m_settings->journal()).load(QDate(2026, 12, 20));
        QCOMPARE(e.status, ReadResult::Error);
        QCOMPARE(change(at("new")), QString());
        QCOMPARE(m_settings->journalFolder(), at("new"));
        QVERIFY(JournalStore(m_settings->journal()).dates().isEmpty());
        QVERIFY(!QFileInfo::exists(at("usb")));
    }

    void links()
    {
        NEEDS_LINKS(m_dir->path());
        const QString day = root() + "/journal/2026-12-20";
        put(day + "/entry.md", "text");
        put(at("outside/pic.jpg"), "picture");
        put(root() + "/journal/2026-12-21/entry.md", "other day");
        QVERIFY(onsystem::makeLink("entry.md", day + "/same-day"));
        QVERIFY(onsystem::makeLink("../../../outside/pic.jpg", day + "/outside"));
        QVERIFY(onsystem::makeLink("../2026-12-21/entry.md", day + "/other-day"));
        QVERIFY(onsystem::makeLink("nowhere", day + "/broken"));
        QVERIFY(QDir().mkpath(at("far/away/new")));
        const auto before = snapshot(root());
        QCOMPARE(change(at("far/away/new")), QString());
        QCOMPARE(snapshot(root()), before);
        const QString copy = at("far/away/new/2026-12-20");
        QCOMPARE(QFileInfo(copy + "/same-day").canonicalFilePath(), QFileInfo(copy + "/entry.md").canonicalFilePath());
        QCOMPARE(QFileInfo(copy + "/outside").canonicalFilePath(), QFileInfo(at("outside/pic.jpg")).canonicalFilePath());
        QVERIFY(!QFileInfo(copy + "/other-day").isSymLink());
        QCOMPARE(contents(copy + "/other-day"), QByteArray("other day"));
        QVERIFY(QFileInfo(copy + "/broken").isSymLink());
    }

    void boardsFollowTheSameRules()
    {
        put(root() + "/boards/a.json", "{\"a\":1}");
        put(root() + "/boards/notes.txt", "not a board");
        put(root() + "/.backups/boards/a/a.json.20261220T100000000Z-000.bak", "{}");
        fillJournal();
        put(root() + "/boards/a.json", "{\"a\":1}");
        put(at("new/hello.txt"), "x");
        const auto before = snapshot(root());
        QSignalSpy journal(m_settings.get(), &Settings::journalFolderChanged);
        QSignalSpy boards(m_settings.get(), &Settings::boardsFolderChanged);
        QCOMPARE(m_settings->changeBoardsFolder(QUrl::fromLocalFile(at("new"))), QString());
        QCOMPARE(journal.count(), 0);
        QCOMPARE(boards.count(), 1);
        QCOMPARE(snapshot(root()), before);
        QCOMPARE(contents(at("new/a.json")), QByteArray("{\"a\":1}"));
        QVERIFY(!QFileInfo::exists(at("new/notes.txt")));
        QCOMPARE(contents(at("new/.backups/a/a.json.20261220T100000000Z-000.bak")), QByteArray("{}"));
        QCOMPARE(Settings(file(), root()).boardsFolder(), at("new"));

        put(at("full/b.json"), "{}");
        const auto there = snapshot(at("full"));
        QCOMPARE(m_settings->changeBoardsFolder(QUrl::fromLocalFile(at("full"))), QString());
        QCOMPARE(snapshot(at("full")), there);
    }

    void picturesMoveWithTheirPages()
    {
        const QString one = "/pictures/" + QString(32, u'1') + ".png", two = "/pictures/" + QString(32, u'2') + ".jpg";
        put(root() + "/boards/a.json", "{\"a\":1}");
        put(root() + "/boards" + one, "first");
        put(root() + "/boards" + two, "second"); // on no page, but maybe on one in the trash
        put(at("new") + one, "first"); // from an earlier stay
        const auto before = snapshot(root());
        QCOMPARE(m_settings->changeBoardsFolder(QUrl::fromLocalFile(at("new"))), QString());
        QCOMPARE(snapshot(root()), before);
        QCOMPARE(contents(at("new") + one), QByteArray("first"));
        QCOMPARE(contents(at("new") + two), QByteArray("second"));
        put(at("odd") + two, "something else");
        QVERIFY(!m_settings->changeBoardsFolder(QUrl::fromLocalFile(at("odd"))).isEmpty());
        QCOMPARE(contents(at("odd") + two), QByteArray("something else"));
    }

    void pathsFollowTheOverride()
    {
        const QByteArray old = qgetenv("SCRAPBOOK_DATA");
        qputenv("SCRAPBOOK_DATA", QFile::encodeName(at("forced")));
        QCOMPARE(defaultRoot(), at("forced"));
        QCOMPARE(settingsFile(), at("forced/settings.ini"));
        QCOMPARE(instanceKey(), at("forced"));
        qunsetenv("SCRAPBOOK_DATA");
        // Only the build that is installed uses the real folders; the flake tests that one.
        const QString dev = isDevBuild() ? QStringLiteral("-dev") : QString();
        QVERIFY(defaultRoot().endsWith("/Scrapbook" + dev));
        QVERIFY(settingsFile().endsWith("/scrapbook" + dev + "/settings.ini"));
        QCOMPARE(instanceKey(), "scrapbook" + dev);
        if (!old.isNull())
            qputenv("SCRAPBOOK_DATA", old);
    }

    // ---- config.toml

    // The comments promise the usual values, so with all of them switched on nothing changes.
    void theTemplateIsRight()
    {
        QString text = QString::fromUtf8(configTemplate());
        QVERIFY(!text.isEmpty());
        const Config plain = readConfig(text.toUtf8());
        QCOMPARE(plain.problems, QStringList());
        QVERIFY(plain.choices.isEmpty() && plain.light.isEmpty() && plain.dark.isEmpty());

        text.replace(QRegularExpression(QStringLiteral("^# (?=[a-z_]+ = )"), QRegularExpression::MultilineOption), QString());
        const Config full = readConfig(text.toUtf8());
        QCOMPARE(full.problems, QStringList());
        QCOMPARE(full.keys, readConfig({}).keys);
        QCOMPARE(full.keys.size(), text.mid(text.indexOf(QStringLiteral("[keys]\n"))).count(QStringLiteral(" = ")));
        for (auto it = full.choices.begin(); it != full.choices.end(); ++it)
            QCOMPARE(it.value(), it.key() == u"writingFont" ? Settings::NerdFont : 0); // the first of the others
        QCOMPARE(full.choices.size(), 5);
        QCOMPARE(full.size, 20);
        QCOMPARE(full.lineHeight, 38);
        QCOMPARE(full.width, 720);
        QCOMPARE(full.light.size(), 13);
        QCOMPARE(full.dark.size(), 13);

        const QString theme = QString::fromUtf8(contents(QFINDTESTDATA("../qml/Theme.qml")));
        for (const auto &[palette, name] : {std::pair(full.light, QStringLiteral("light")), std::pair(full.dark, QStringLiteral("night"))}) {
            for (auto it = palette.begin(); it != palette.end(); ++it) {
                if (it.key() != u"accent")
                    QVERIFY2(theme.contains(QStringLiteral("%1.%2 ?? \"%3\"").arg(name, it.key(), it.value().toString())), qPrintable(name + it.key()));
                else
                    QVERIFY(theme.contains(QStringLiteral("[\"%1\"").arg(it.value().toString())));
            }
        }
    }

    void configMistakes_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<QString>("problem"); // part of it
        QTest::newRow("unknown") << QByteArray("[look]\nacent = 'moss'") << QStringLiteral("line 2: there is no setting called \"acent\"");
        QTest::newRow("section") << QByteArray("[lok]\n") << QStringLiteral("line 1: there is no setting called \"lok\"");
        QTest::newRow("no section") << QByteArray("look = 1") << QStringLiteral("[look]");
        QTest::newRow("word") << QByteArray("[look]\nmode = 'drak'") << QStringLiteral("mode can be \"light\", \"dark\"");
        QTest::newRow("word type") << QByteArray("[look]\nmode = 3") << QStringLiteral("mode can be");
        QTest::newRow("size") << QByteArray("[writing]\nsize = 900") << QStringLiteral("size can be a number from 10 to 60");
        QTest::newRow("nan") << QByteArray("[writing]\nsize = nan") << QStringLiteral("size can be a number");
        QTest::newRow("bool") << QByteArray("[writing]\nwidth = true") << QStringLiteral("width can be a number");
        QTest::newRow("font") << QByteArray("[writing]\nfont = 3") << QStringLiteral("font should be a name");
        QTest::newRow("colour") << QByteArray("[colors.dark]\nink = 'white'") << QStringLiteral("ink should be a colour like");
        QTest::newRow("palette") << QByteArray("[colors]\nink = '#ffffff'") << QStringLiteral("no setting called \"ink\"");
        QTest::newRow("key") << QByteArray("[keys]\nsearch = 'Ctrl+Nope'") << QStringLiteral("should look like");
        QTest::newRow("letter") << QByteArray("[keys]\nsearch = 'x'") << QStringLiteral("could not type");
        QTest::newRow("shift") << QByteArray("[keys]\nsearch = 'Shift+X'") << QStringLiteral("could not type");
        QTest::newRow("copy") << QByteArray("[keys]\nsearch = 'Ctrl+C'") << QStringLiteral("already used");
        QTest::newRow("twice") << QByteArray("[keys]\nsearch = 'Ctrl+G'\nexport = 'ctrl+g'") << QStringLiteral("used twice");
    }
    void configMistakes()
    {
        QFETCH(QByteArray, text);
        QFETCH(QString, problem);
        const Config config = readConfig(text + "\n[colors.light]\npaper = '#ABCDEF'\n");
        QCOMPARE(config.problems.size(), 1);
        QVERIFY2(config.problems.first().contains(problem), qPrintable(config.problems.first()));
        QVERIFY(!config.broken);
        QCOMPARE(config.light.value(QStringLiteral("paper")).toString(), QStringLiteral("#abcdef")); // the rest counts
        QCOMPARE(config.keys.size(), readConfig({}).keys.size());
    }

    void macKeys()
    {
        // Names from a Mac count everywhere.
        const auto keys = [](const QByteArray &text, const QString &action) {
            return readConfig("[keys]\n" + text).keys.value(action).toStringList();
        };
        QCOMPARE(keys("search = 'Cmd+G'", QStringLiteral("search")), QStringList{QStringLiteral("Ctrl+G")});
        QCOMPARE(keys("search = 'command+option+G'", QStringLiteral("search")), QStringList{QStringLiteral("Ctrl+Alt+G")});
        const bool was = qEnvironmentVariableIsSet("SCRAPBOOK_AS");
        const QByteArray before = qgetenv("SCRAPBOOK_AS");
        const auto back = qScopeGuard([&] { was ? qputenv("SCRAPBOOK_AS", before) : qunsetenv("SCRAPBOOK_AS"); });
        qputenv("SCRAPBOOK_AS", "mac");
        QCOMPARE(keys("", QStringLiteral("previous")).value(0), QStringLiteral("Ctrl+["));
        QCOMPARE(shownKeys(QStringLiteral("Ctrl+Alt+Left")), QStringLiteral("Cmd+Option+Left"));
        for (const QByteArray key : {"Cmd+L", "Cmd+Q", "Option+Left", "Option+L"})
            QCOMPARE(readConfig("[keys]\nsearch = '" + key + "'").problems.size(), 1);
        QByteArray text = configTemplate();
        QVERIFY(!text.contains("Ctrl+") && text.contains("Cmd+R") && text.contains("Cmd+["));
        const qsizetype from = text.indexOf("[keys]\n");
        const Config full = readConfig(text.first(from) + text.sliced(from).replace("\n# ", "\n"));
        QVERIFY2(full.problems.isEmpty(), qPrintable(full.problems.join(u'\n')));
        QCOMPARE(full.keys, readConfig({}).keys);
    }
    void keysMoveAndGo()
    {
        const Config config = readConfig("[keys]\nsearch = 'Ctrl+P'\nexport = ''\ntoday = ['Super+T', 'F5']\n");
        QCOMPARE(config.problems, QStringList());
        QCOMPARE(config.keys.value(QStringLiteral("search")).toStringList(), QStringList{QStringLiteral("Ctrl+P")});
        QCOMPARE(config.keys.value(QStringLiteral("find_page")).toStringList(), QStringList()); // had it before
        QCOMPARE(config.keys.value(QStringLiteral("export")).toStringList(), QStringList());
        QCOMPARE(config.keys.value(QStringLiteral("today")).toStringList(), (QStringList{QStringLiteral("Meta+T"), QStringLiteral("F5")}));
    }

    void configWinsAndNothingIsWritten()
    {
        const QTemporaryDir dir;
        const QString ini = dir.filePath(QStringLiteral("settings.ini")), toml = dir.filePath(QStringLiteral("config.toml"));
        put(ini, "[General]\naccent=Plum\ncolorMode=Light\n");
        put(toml, "[look]\nmode = 'dark'\n[writing]\nsize = 30\n");
        const QByteArray before = contents(ini);
        Settings settings(ini, dir.path());
        QCOMPARE(settings.colorMode(), Settings::Dark);
        QCOMPARE(settings.accent(), Settings::Plum);
        settings.setColorMode(Settings::FollowSystem);
        settings.setTextSize(Settings::Large);
        QCOMPARE(settings.colorMode(), Settings::Dark);
        QCOMPARE(contents(ini), before);
        settings.setAccent(Settings::Moss);
        QCOMPARE(settings.accent(), Settings::Moss);
        QCOMPARE(contents(toml), QByteArray("[look]\nmode = 'dark'\n[writing]\nsize = 30\n"));
    }

    void configIsReadAgain()
    {
        const QTemporaryDir dir, elsewhere;
        const QString toml = dir.filePath(QStringLiteral("config.toml")), other = elsewhere.filePath(QStringLiteral("mine.toml"));
        Settings settings(dir.filePath(QStringLiteral("settings.ini")), dir.path());
        QCOMPARE(settings.colorMode(), Settings::Light);
        QCoreApplication::processEvents(); // starts watching
        put(toml, "[look]\nmode = 'dark'\n"); // new
        QTRY_COMPARE(settings.colorMode(), Settings::Dark);
        put(toml, "[look]\nmode = 'system'\n"); // in place
        QTRY_COMPARE(settings.colorMode(), Settings::FollowSystem);
        put(toml, "[look\nmode = 'dark'\n"); // broken: what worked stays
        QTRY_VERIFY(!settings.configProblem().isEmpty());
        QCOMPARE(settings.colorMode(), Settings::FollowSystem);
        put(toml + u'~', "[look]\nmode = 'dark'\n"); // swapped, as most editors do
        QVERIFY(onsystem::replace(toml + u'~', toml));
        QTRY_COMPARE(settings.colorMode(), Settings::Dark);
        QCOMPARE(settings.configProblem(), QString());
        QVERIFY(QFile::remove(toml));
        QTRY_COMPARE(settings.colorMode(), Settings::Light);
        QVERIFY(!settings.hasConfig());
        NEEDS_LINKS(dir.path());
        put(other, "[look]\nmode = 'dark'\n"); // a link, as in most dotfiles
        QVERIFY(onsystem::makeLink(other, toml));
        QTRY_COMPARE(settings.colorMode(), Settings::Dark);
        put(other, "[look]\nmode = 'system'\n");
        QTRY_COMPARE(settings.colorMode(), Settings::FollowSystem);
    }

    void configIsFoundLater()
    {
        const QTemporaryDir dir;
        const QString toml = dir.filePath(QStringLiteral("a/b/config.toml"));
        Settings settings(dir.filePath(QStringLiteral("a/b/settings.ini")), dir.path());
        QCoreApplication::processEvents();
        QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("a")))); // the folders come one by one
        QTest::qWait(200);
        QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("a/b"))));
        QTest::qWait(200);
        put(toml, "[look]\nmode = 'dark'\n");
        QTRY_COMPARE(settings.colorMode(), Settings::Dark);

        NEEDS_LINKS(dir.path());
        const QString one = dir.filePath(QStringLiteral("one")), two = dir.filePath(QStringLiteral("two"));
        put(one, "[look]\nmode = 'light'\n");
        put(two, "[look]\nmode = 'system'\n");
        QVERIFY(QFile::remove(toml) && onsystem::makeLink(one, toml));
        QTRY_COMPARE(settings.colorMode(), Settings::Light);
        QVERIFY(onsystem::makeLink(two, toml + u'~')); // the link now leads elsewhere
        QVERIFY(onsystem::replace(toml + u'~', toml));
        QTRY_COMPARE(settings.colorMode(), Settings::FollowSystem);
        QTest::qWait(200);
        put(two, "[look]\nmode = 'dark'\n");
        QTRY_COMPARE(settings.colorMode(), Settings::Dark);

        QVERIFY(QFile::remove(toml));
        put(toml, "[look]\nmode = 'dark'\n");
        QTRY_COMPARE(settings.colorMode(), Settings::Dark);
        if (!onsystem::rightsCount())
            return; // may read everything
        onsystem::Closed closed(toml, onsystem::Closed::Entirely);
        QVERIFY(closed.worked());
        QTRY_VERIFY(settings.configProblem().contains(QStringLiteral("could not be read")));
        QCOMPARE(settings.colorMode(), Settings::Dark);
        closed.open();
        QTRY_COMPARE(settings.configProblem(), QString());
    }

    void configIsMadeOnlyOnce()
    {
        const QTemporaryDir dir;
        const QString toml = dir.filePath(QStringLiteral("deep/config.toml"));
        Settings settings(dir.filePath(QStringLiteral("deep/settings.ini")), dir.path());
        QVERIFY(!QFileInfo::exists(toml)); // not unasked
        QCOMPARE(settings.createConfig(), QString());
        QCOMPARE(contents(toml), configTemplate());
        QVERIFY(settings.hasConfig());
        QCOMPARE(settings.fixed(), QStringList());
        put(toml, "# mine\n");
        QVERIFY(!settings.createConfig().isEmpty());
        QCOMPARE(contents(toml), QByteArray("# mine\n"));
    }
};

QTEST_GUILESS_MAIN(TestSettings)
#include "test_settings.moc"
