#include "onsystem.h"

#include "common/safefile.h"
#include "journal/journalstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace scrapbook;

namespace {

const QDate kDay(2026, 12, 22);
constexpr int kHammerSize = 300'000;

void put(const QString &path, const QByteArray &data)
{
    QVERIFY(QDir().mkpath(QFileInfo(path).path()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(data), data.size());
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray("<unreadable>");
}

// Child process: keeps replacing one file with a run of a single letter until killed.
int hammer(const QString &path, const QString &backups)
{
    QByteArray fingerprint = readFile(path).fingerprint;
    for (int i = 0;; ++i) {
        const WriteResult r = writeFile(path, QByteArray(kHammerSize, char('a' + i % 26)), fingerprint, backups);
        if (r.status == WriteResult::Error || r.status == WriteResult::Conflict)
            return 1;
        fingerprint = r.fingerprint;
    }
}

}

class TestJournalStore : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    QString root() const { return m_dir->path() + "/data"; }
    JournalStore store() const { return JournalStore({root() + "/journal", root() + "/.backups/journal", false}); }
    QString backupDir() const { return root() + "/.backups/journal/2026-12-22"; }
    QStringList backups() const { return QDir(backupDir()).entryList(QDir::Files | QDir::Hidden, QDir::Name); }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
    }

    void emptyDayCreatesNothing()
    {
        QCOMPARE(store().load(kDay).status, ReadResult::Missing);
        const auto r = store().save(kDay, " \n\t", {});
        QCOMPARE(r.status, WriteResult::Unchanged);
        QVERIFY(r.fingerprint.isEmpty());
        QVERIFY(!QFileInfo::exists(root()));
    }

    void roundTrip_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("plain") << QStringLiteral("hello\n\n- list\n");
        QTest::newRow("nepali") << QStringLiteral("आज राम्रो दिन थियो।");
        QTest::newRow("emoji") << QStringLiteral("🌧️👩‍👩‍👧 café");
        QTest::newRow("no-break space") << QStringLiteral("a\u00a0b\r\nc");
    }
    void roundTrip()
    {
        QFETCH(QString, text);
        const auto saved = store().save(kDay, text, {});
        QCOMPARE(saved.status, WriteResult::Saved);
        const auto loaded = store().load(kDay);
        QCOMPARE(loaded.status, ReadResult::Ok);
        QCOMPARE(loaded.text, text);
        QCOMPARE(loaded.fingerprint, saved.fingerprint);
    }

    void privatePermissions()
    {
#ifdef Q_OS_WIN
        QSKIP("on Windows, files inherit the rights of the user's own folder");
#endif
        QCOMPARE(store().save(kDay, "secret", {}).status, WriteResult::Saved);
        const auto others = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup
                          | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
        for (const QString &p : {root(), root() + "/journal", root() + "/journal/2026-12-22", store().entryPath(kDay)})
            QVERIFY2(!(QFileInfo(p).permissions() & others), qPrintable(p));
    }

    void unchangedTouchesNothing()
    {
        const auto first = store().save(kDay, "same", {});
        const QDateTime before = QFileInfo(store().entryPath(kDay)).lastModified();
        QThread::msleep(20);
        const auto again = store().save(kDay, "same", first.fingerprint);
        QCOMPARE(again.status, WriteResult::Unchanged);
        QCOMPARE(again.fingerprint, first.fingerprint);
        QCOMPARE(QFileInfo(store().entryPath(kDay)).lastModified(), before);
        QVERIFY(backups().isEmpty());
    }

    void backsUpOncePerDay()
    {
        put(store().entryPath(kDay), "yesterday");
        put(backupDir() + "/entry.md.20200101T120000000Z-000.bak", "ancient");
        auto fp = store().load(kDay).fingerprint;
        for (const char *text : {"one", "two", "three"}) {
            const auto r = store().save(kDay, text, fp);
            QCOMPARE(r.status, WriteResult::Saved);
            fp = r.fingerprint;
        }
        QCOMPARE(backups().size(), 2);
        QCOMPARE(contents(backupDir() + "/" + backups().last()), QByteArray("yesterday"));
    }

    void conflictIsRefusedThenOverwriteKeepsBackup()
    {
        const auto mine = store().save(kDay, "mine", {});
        const auto second = store().save(kDay, "mine 2", mine.fingerprint); // uses up today's backup
        put(store().entryPath(kDay), "edited elsewhere");
        QCOMPARE(store().save(kDay, "mine 3", second.fingerprint).status, WriteResult::Conflict);
        QCOMPARE(contents(store().entryPath(kDay)), QByteArray("edited elsewhere"));

        const auto forced = store().save(kDay, "mine 3", second.fingerprint, OnConflict::Overwrite);
        QCOMPARE(forced.status, WriteResult::Saved);
        QCOMPARE(store().load(kDay).text, QStringLiteral("mine 3"));
        QCOMPARE(backups().size(), 2);
        QCOMPARE(contents(backupDir() + "/" + backups().last()), QByteArray("edited elsewhere"));
    }

    void unexpectedFileOnNewDayIsConflict()
    {
        put(store().entryPath(kDay), "already here");
        QCOMPARE(store().save(kDay, "new", {}).status, WriteResult::Conflict);
        QCOMPARE(contents(store().entryPath(kDay)), QByteArray("already here"));
        // The same text from elsewhere is nothing to argue about.
        QCOMPARE(store().save(kDay, "already here", {}).status, WriteResult::Unchanged);
    }

    void deletedElsewhereIsConflictAndOverwriteRecreates()
    {
        const auto r = store().save(kDay, "text", {});
        QVERIFY(QFile::remove(store().entryPath(kDay)));
        QCOMPARE(store().save(kDay, "text 2", r.fingerprint).status, WriteResult::Conflict);
        QVERIFY(!QFileInfo::exists(store().entryPath(kDay)));
        QCOMPARE(store().save(kDay, "text 2", r.fingerprint, OnConflict::Overwrite).status, WriteResult::Saved);
        QCOMPARE(store().load(kDay).text, QStringLiteral("text 2"));
    }

    void symlinkStaysSymlink()
    {
        NEEDS_LINKS(m_dir->path());
        const QString real = m_dir->path() + "/elsewhere.md";
        put(real, "old");
        QVERIFY(QDir().mkpath(QFileInfo(store().entryPath(kDay)).path()));
        QVERIFY(onsystem::makeLink(real, store().entryPath(kDay)));
        QCOMPARE(store().save(kDay, "new", store().load(kDay).fingerprint).status, WriteResult::Saved);
        QVERIFY(QFileInfo(store().entryPath(kDay)).isSymLink());
        QCOMPARE(contents(real), QByteArray("new"));
        QCOMPARE(contents(backupDir() + "/" + backups().value(0)), QByteArray("old"));
    }

    void damagedTextIsAnError_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("bad byte") << QByteArray("ok \xff ok");
        QTest::newRow("cut-off character") << QByteArray("ok \xe0\xa4");
    }
    void damagedTextIsAnError()
    {
        QFETCH(QByteArray, bytes);
        put(store().entryPath(kDay), bytes);
        const auto e = store().load(kDay);
        QCOMPARE(e.status, ReadResult::Error);
        QVERIFY(!e.error.isEmpty());
        QCOMPARE(store().save(kDay, "replacement", {}).status, WriteResult::Conflict);
        QCOMPARE(contents(store().entryPath(kDay)), bytes);
    }

    void unreadableFileIsAnError()
    {
        NEEDS_RIGHTS();
        put(store().entryPath(kDay), "hidden");
        onsystem::Closed closed(store().entryPath(kDay), onsystem::Closed::Entirely);
        QVERIFY(closed.worked());
        QCOMPARE(store().load(kDay).status, ReadResult::Error);
        QCOMPARE(store().save(kDay, "x", {}, OnConflict::Overwrite).status, WriteResult::Error);
        closed.open();
        QCOMPARE(contents(store().entryPath(kDay)), QByteArray("hidden"));
    }

#ifdef Q_OS_WIN
    // Scanners and OneDrive open what was just saved. A moment is waited for, longer is an error.
    void anotherProgramHasItOpen()
    {
        const auto r = store().save(kDay, "old", {});
        const std::wstring name = QDir::toNativeSeparators(store().entryPath(kDay)).toStdWString();
        const auto hold = [&](DWORD share) { return ::CreateFileW(name.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr); };
        HANDLE held = hold(FILE_SHARE_READ);
        QVERIFY(held != INVALID_HANDLE_VALUE);
        const std::unique_ptr<QThread> later(QThread::create([&] { QThread::msleep(150); ::CloseHandle(held); }));
        later->start();
        const auto second = store().save(kDay, "new", r.fingerprint);
        later->wait();
        QCOMPARE(second.error, QString());
        QCOMPARE(second.status, WriteResult::Saved);

        for (const DWORD share : {DWORD(FILE_SHARE_READ), DWORD(0)}) {
            held = hold(share);
            const auto failed = store().save(kDay, "newer", second.fingerprint);
            ::CloseHandle(held);
            QCOMPARE(failed.status, WriteResult::Error);
            QVERIFY(!failed.error.isEmpty());
            QCOMPARE(contents(store().entryPath(kDay)), QByteArray("new"));
            QCOMPARE(QDir(QFileInfo(store().entryPath(kDay)).path()).entryList(QDir::Files | QDir::Hidden).size(), 1); // nothing left behind
        }
        QCOMPARE(store().save(kDay, "newer", second.fingerprint).status, WriteResult::Saved);
    }
#endif

    void unwritableEntryFolder()
    {
        NEEDS_RIGHTS();
        const auto r = store().save(kDay, "old", {});
        const QString folder = QFileInfo(store().entryPath(kDay)).path();
        onsystem::Closed closed(folder);
        QVERIFY(closed.worked());
        const auto failed = store().save(kDay, "new", r.fingerprint);
        closed.open();
        QCOMPARE(failed.status, WriteResult::Error);
        QVERIFY(!failed.error.isEmpty());
        QCOMPARE(contents(store().entryPath(kDay)), QByteArray("old"));
    }

    void failedBackupMeansNoWrite()
    {
        const auto r = store().save(kDay, "old", {});
        put(root() + "/.backups", "a file where the folder should be");
        const auto failed = store().save(kDay, "new", r.fingerprint);
        QCOMPARE(failed.status, WriteResult::Error);
        QVERIFY(!failed.error.isEmpty());
        QCOMPARE(contents(store().entryPath(kDay)), QByteArray("old"));
    }

    void wipingADaysWritingKeepsIt()
    {
        QByteArray print = store().save(kDay, "H", {}).fingerprint;
        const auto save = [&](const QString &text) {
            const WriteResult r = store().save(kDay, text, print);
            QCOMPARE(r.status, WriteResult::Saved);
            print = r.fingerprint;
        };
        save("Hello"); // today's ordinary backup now holds just "H"
        const QString full = QString("a day of writing ").repeated(50);
        save(full);
        const auto kept = [&](const QString &text) {
            return std::ranges::any_of(backups(), [&](const QString &name) {
                return contents(backupDir() + "/" + name) == text.toUtf8();
            });
        };
        QVERIFY(!kept(full));
        for (qsizetype n = full.size() - 5; n > 0; n -= 5) // deleted bit by bit
            save(full.first(n));
        save("");
        QVERIFY(kept(full));
        QVERIFY2(backups().size() <= 3, "small edits must not each make a backup");
        save("short");
        save("");
        QVERIFY(kept(full));
    }

    void pruningOnlyRemovesOurOldest()
    {
        put(store().entryPath(kDay), "current");
        for (int i = 10; i <= 50; ++i)
            put(backupDir() + "/entry.md.20200101T12" + QString::number(i) + "00000Z-000.bak", "old");
        const QStringList strangers{"entry.md.bak", "notes.txt", "other.md.20200101T120000000Z-000.bak",
                                    "entryXmd.20200101T120000000Z-000.bak", "entry.md.20200101T120000000Z-000.bak.txt"};
        for (const QString &name : strangers)
            put(backupDir() + "/" + name, "keep");
        QCOMPARE(store().save(kDay, "next", store().load(kDay).fingerprint).status, WriteResult::Saved);
        const QStringList left = backups();
        for (const QString &name : strangers)
            QVERIFY2(left.contains(name), qPrintable(name));
        QCOMPARE(left.size() - strangers.size(), 30);
        QVERIFY(!left.contains("entry.md.20200101T122100000Z-000.bak"));
        QVERIFY(left.contains("entry.md.20200101T122200000Z-000.bak"));
    }

    void rapidOverwritesNeverReuseABackupName()
    {
        put(store().entryPath(kDay), "v0");
        for (int i = 1; i <= 10; ++i)
            QCOMPARE(store().save(kDay, QStringLiteral("v%1").arg(i), "wrong", OnConflict::Overwrite).status, WriteResult::Saved);
        const QStringList names = backups();
        QCOMPARE(names.size(), 10);
        for (int i = 0; i < 10; ++i)
            QCOMPARE(contents(backupDir() + "/" + names[i]), "v" + QByteArray::number(i));
    }

    void datesListsRealEntriesOnly()
    {
        auto s = store();
        s.save(QDate(2026, 12, 21), "b", {});
        s.save(QDate(2025, 1, 2), "a", {});
        put(root() + "/journal/2026-12-20/entry.md", "");
        put(root() + "/journal/2026-12-19/entry.md", " \n");
        put(root() + "/journal/2026-02-31/entry.md", "x");
        put(root() + "/journal/notes/entry.md", "x");
        QVERIFY(QDir().mkpath(root() + "/journal/2026-12-18"));
        QCOMPARE(s.dates(), (QList<QDate>{QDate(2025, 1, 2), QDate(2026, 12, 21)}));
    }

    void chosenFolderMustExist()
    {
        const QString chosen = root() + "/usb";
        JournalStore s({chosen, chosen + "/.backups", true});
        const auto e = s.load(kDay);
        QCOMPARE(e.status, ReadResult::Error);
        QVERIFY(e.error.contains("missing"));
        for (const char *text : {"words", ""}) {
            const auto r = s.save(kDay, text, {}, OnConflict::Overwrite);
            QCOMPARE(r.status, WriteResult::Error);
            QVERIFY(r.error.contains("missing"));
        }
        QVERIFY(s.dates().isEmpty());
        QVERIFY(!QFileInfo::exists(root()));

        QVERIFY(QDir().mkpath(chosen));
        QCOMPARE(s.load(kDay).status, ReadResult::Missing);
        const auto first = s.save(kDay, "words", {});
        QCOMPARE(first.status, WriteResult::Saved);
        QCOMPARE(s.save(kDay, "more", first.fingerprint).status, WriteResult::Saved);
        QCOMPARE(contents(chosen + "/2026-12-22/entry.md"), QByteArray("more"));
        QCOMPARE(QDir(chosen + "/.backups/2026-12-22").entryList({"*.bak"}, QDir::Files).size(), 1);
        QCOMPARE(s.dates(), QList<QDate>{kDay});
    }

    void invalidDate()
    {
        QCOMPARE(store().load(QDate()).status, ReadResult::Error);
        QCOMPARE(store().save(QDate(), "x", {}).status, WriteResult::Error);
        QVERIFY(!QFileInfo::exists(root()));
    }

    void killedWhileSavingLeavesACompleteFile()
    {
        const QString path = root() + "/file.md";
        const QString kept = root() + "/kept";
        QSet<char> seen;
        for (int round = 0; round < 25 || (round < 100 && seen.size() <= 3); ++round) { // more on a busy machine
            QProcess child;
            child.start(QCoreApplication::applicationFilePath(), {"--hammer", path, kept});
            QVERIFY(child.waitForStarted());
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path), 5000);
            QThread::msleep(90 + round % 25 * 5);
            QCOMPARE(child.state(), QProcess::Running);
            child.kill();
            QVERIFY(child.waitForFinished());
            QCOMPARE(child.exitStatus(), QProcess::CrashExit);
            const QByteArray data = contents(path);
            QCOMPARE(data.size(), kHammerSize);
            QCOMPARE(data.count(data[0]), kHammerSize);
            seen.insert(data[0]);
            for (const QString &name : QDir(kept).entryList({"*.bak"}, QDir::Files))
                QCOMPARE(QFileInfo(kept + "/" + name).size(), kHammerSize);
        }
        QVERIFY2(seen.size() > 3, "the child was killed before it saved much");
    }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() == 4 && args[1] == "--hammer")
        return hammer(args[2], args[3]);
    TestJournalStore test;
    return QTest::qExec(&test, argc, argv);
}

#include "test_journalstore.moc"
