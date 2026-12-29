#include "common/paths.h"
#include "common/settings.h"
#include "journal/journalstore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <csignal>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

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
    const timespec times[2] = {{1'600'000'000, 0}, {1'600'000'000 + path.size(), 123'000'000}};
    QCOMPARE(::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), times, 0), 0);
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
        struct stat info{};
        ::lstat(QFile::encodeName(path).constData(), &info);
        QByteArray what = "folder";
        if (S_ISLNK(info.st_mode))
            what = "link " + QFileInfo(path).readSymLink().toUtf8();
        else if (S_ISREG(info.st_mode))
            what = QCryptographicHash::hash(contents(path), QCryptographicHash::Sha256).toHex();
        all << QStringLiteral("%1 %2 %3.%4 %5").arg(path.mid(dir.size()), QString::number(info.st_mode, 8))
                   .arg(info.st_mtim.tv_sec).arg(info.st_mtim.tv_nsec).arg(QString::fromUtf8(what));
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
        QCOMPARE(m_settings->writingFont(), Settings::Handwriting);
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
        m_settings->setExportFolder("/tmp/somewhere/");
        open();
        QCOMPARE(m_settings->exportFolder(), QString("/tmp/somewhere"));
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
        if (geteuid() == 0)
            QSKIP("root ignores permissions");
        QCOMPARE(m_settings->setPinned("a", true), QString());
        QSignalSpy spy(m_settings.get(), &Settings::pinnedPagesChanged);
        QVERIFY(QFile::setPermissions(file(), QFile::ReadOwner));
        QVERIFY(QFile::setPermissions(at("config"), QFile::ReadOwner | QFile::ExeOwner));
        const QString add = m_settings->setPinned("b", true), drop = m_settings->setPinned("a", false);
        QVERIFY(QFile::setPermissions(at("config"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(QFile::setPermissions(file(), QFile::ReadOwner | QFile::WriteOwner));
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
        QCOMPARE(m_settings->writingFont(), Settings::Handwriting);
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
        struct stat info{};
        QCOMPARE(::stat(QFile::encodeName(root()).constData(), &info), 0);
        QCOMPARE(info.st_mode & 0777, 0700u);
    }

    void sameFolderChangesNothing()
    {
        fillJournal();
        QVERIFY(QFile::link(root() + "/journal", at("alias")));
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
        fillJournal();
        QVERIFY(QDir().mkpath(root() + "/boards/sub"));
        QVERIFY(QDir().mkpath(root() + "/.backups/boards"));
        put(at("file"), "a file");
        QVERIFY(QFile::link(root() + "/journal/2026-12-20", at("link-inside")));
        QVERIFY(QFile::link(root() + "/boards", at("link-to-boards")));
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
        if (geteuid() == 0)
            QSKIP("root ignores permissions");
        fillJournal();
        QVERIFY(QDir().mkpath(at("new")));
        QVERIFY(QFile::setPermissions(at("new"), QFile::ReadOwner | QFile::ExeOwner));
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        nothingHappened(change(at("new")), at("new"), before, there);
        QFile::setPermissions(at("new"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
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
        if (geteuid() == 0)
            QSKIP("root ignores permissions");
        QFETCH(QString, path);
        fillJournal();
        put(at("new/holiday.txt"), "not ours");
        const QString locked = root() + path;
        const auto normal = QFileInfo(locked).permissions();
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        QVERIFY(QFile::setPermissions(locked, QFile::Permissions()));
        const QString why = change(at("new"));
        QVERIFY(QFile::setPermissions(locked, normal));
        nothingHappened(why, at("new"), before, there);
    }

    void diskErrorHalfway()
    {
        fillJournal();
        put(at("new/holiday.txt"), "not ours");
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        // Big files fail to write, as on a full disk; the small ones before them succeed.
        ::signal(SIGXFSZ, SIG_IGN);
        rlimit old{};
        ::getrlimit(RLIMIT_FSIZE, &old);
        rlimit small{100'000, old.rlim_max};
        QCOMPARE(::setrlimit(RLIMIT_FSIZE, &small), 0);
        const QString why = change(at("new"));
        ::setrlimit(RLIMIT_FSIZE, &old);
        nothingHappened(why, at("new"), before, there);
        // And it works once there is room.
        QCOMPARE(change(at("new")), QString());
    }

    void settingsFileCannotBeSaved()
    {
        if (geteuid() == 0)
            QSKIP("root ignores permissions");
        fillJournal();
        m_settings->setAccent(Settings::Moss);
        QVERIFY(QDir().mkpath(at("new")));
        const auto before = snapshot(root());
        const auto there = snapshot(at("new"));
        QVERIFY(QFile::setPermissions(file(), QFile::ReadOwner));
        QVERIFY(QFile::setPermissions(at("config"), QFile::ReadOwner | QFile::ExeOwner));
        QSignalSpy spy(m_settings.get(), &Settings::journalFolderChanged);
        const QString why = change(at("new"));
        // Using a folder that already has entries must fail in the same way.
        put(at("full/2025-01-01/entry.md"), "x");
        const QString whyFull = change(at("full"));
        QVERIFY(QFile::setPermissions(at("config"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(QFile::setPermissions(file(), QFile::ReadOwner | QFile::WriteOwner));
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
        const QString day = root() + "/journal/2026-12-20";
        put(day + "/entry.md", "text");
        put(at("outside/pic.jpg"), "picture");
        put(root() + "/journal/2026-12-21/entry.md", "other day");
        QCOMPARE(::symlink("entry.md", QFile::encodeName(day + "/same-day").constData()), 0);
        QCOMPARE(::symlink("../../../outside/pic.jpg", QFile::encodeName(day + "/outside").constData()), 0);
        QCOMPARE(::symlink("../2026-12-21/entry.md", QFile::encodeName(day + "/other-day").constData()), 0);
        QCOMPARE(::symlink("nowhere", QFile::encodeName(day + "/broken").constData()), 0);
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
};

QTEST_GUILESS_MAIN(TestSettings)
#include "test_settings.moc"
