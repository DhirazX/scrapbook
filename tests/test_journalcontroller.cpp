#include "journal/journalcontroller.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace scrapbook;

class TestJournalController : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QQuickItem> m_editor;
    std::unique_ptr<JournalController> m_journal;
    QQmlEngine m_engine;
    const QString m_today = QDate::currentDate().toString(Qt::ISODate);

    static DataFolder folderIn(const QTemporaryDir &dir)
    {
        return {dir.filePath("journal"), dir.filePath(".backups/journal"), false};
    }
    QString path(const QString &day) const { return m_dir->filePath("journal/" + day + "/entry.md"); }
    QByteArray onDisk(const QString &day) const
    {
        QFile f(path(day));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<none>");
    }
    void write(const QString &day, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path(day)).path());
        QFile f(path(day));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    void type(const char *text) 
    {
        for (; *text; ++text)
            QTest::keyClick(m_window.get(), *text);
    }
    void press(Qt::Key key, Qt::KeyboardModifiers mods = {}) { QTest::keyClick(m_window.get(), key, mods); }
    QString shown() const { return m_editor->property("text").toString(); }
    void start()
    {
        m_journal = std::make_unique<JournalController>(folderIn(*m_dir), nullptr);
        m_journal->setEditor(m_editor.get());
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_window = std::make_unique<QQuickWindow>();
        QQmlComponent component(&m_engine);
        component.setData("import QtQuick\nTextEdit { width: 400; height: 400; focus: true; wrapMode: TextEdit.Wrap }", {});
        m_editor.reset(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY(m_editor);
        m_editor->setParentItem(m_window->contentItem());
        m_window->show();
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        m_editor->forceActiveFocus();
        start();
    }
    void cleanup()
    {
        m_journal.reset();
        m_editor.reset();
        m_window.reset();
    }

    void emptyDayCreatesNothing()
    {
        QCOMPARE(m_journal->day(), m_today);
        QVERIFY(m_journal->step(-1));
        QVERIFY(m_journal->step(1));
        QVERIFY(QDir(m_dir->path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }
    void autosavesAfterAPause()
    {
        type("hello");
        QCOMPARE(m_journal->state(), JournalController::Unsaved);
        QTRY_COMPARE_WITH_TIMEOUT(onDisk(m_today), QByteArray("hello"), 2000);
        QTRY_COMPARE(m_journal->state(), JournalController::Saved);
        QCOMPARE(m_journal->daysWithEntries(), QStringList{m_today});
    }
    void savesWhileTypingNonStop()
    {
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < 1400) { // never pauses long enough for the quiet timer
            type("a");
            QTest::qWait(30);
        }
        QVERIFY(onDisk(m_today).startsWith("aaa"));
    }
    void eachDayKeepsItsOwnText()
    {
        type("today");
        QVERIFY(m_journal->step(-1));
        QCOMPARE(onDisk(m_today), QByteArray("today"));
        QCOMPARE(shown(), QString());
        press(Qt::Key_Z, Qt::ControlModifier); // must not bring back the other day's text
        QCOMPARE(shown(), QString());
        type("yesterday");
        QVERIFY(m_journal->openToday());
        QCOMPARE(shown(), QStringLiteral("today"));
        QCOMPARE(m_journal->daysWithEntries().size(), 2);
    }
    void openingAndLeavingDoesNotRewrite()
    {
        const QByteArray original = "caf\xc3\xa9\xc2\xa0nbsp\r\nline\xe2\x80\xa8sep\n\n";
        write("2020-01-02", original);
        QVERIFY(m_journal->open("2020-01-02"));
        QTest::qWait(700);
        QVERIFY(m_journal->openToday());
        QCOMPARE(onDisk("2020-01-02"), original);
    }
    void editingKeepsUnusualCharacters()
    {
        write("2020-01-02", "a\xc2\xa0" "b\n\xe0\xa4\xa8\xe0\xa5\x87 \xf0\x9f\x99\x82");
        QVERIFY(m_journal->open("2020-01-02"));
        type("!");
        QVERIFY(m_journal->flush());
        QCOMPARE(onDisk("2020-01-02"), QByteArray("a\xc2\xa0" "b\n\xe0\xa4\xa8\xe0\xa5\x87 \xf0\x9f\x99\x82!"));
    }
    void conflictStaysPutUntilResolved()
    {
        type("mine");
        QVERIFY(m_journal->flush());
        write(m_today, "theirs");
        type("!");
        QVERIFY(!m_journal->flush());
        QCOMPARE(m_journal->state(), JournalController::Conflict);
        QVERIFY(!m_journal->step(-1));
        QCOMPARE(m_journal->day(), m_today);
        QCOMPARE(shown(), QStringLiteral("mine!"));
        QCOMPARE(onDisk(m_today), QByteArray("theirs"));
        m_journal->keepMine();
        QCOMPARE(m_journal->state(), JournalController::Saved);
        QCOMPARE(onDisk(m_today), QByteArray("mine!"));
    }
    void conflictCanUseDisk()
    {
        type("mine");
        QVERIFY(m_journal->flush());
        write(m_today, "theirs");
        type("!");
        QVERIFY(!m_journal->flush());
        m_journal->useDisk();
        QCOMPARE(m_journal->state(), JournalController::Saved);
        QCOMPARE(shown(), QStringLiteral("theirs"));
    }
    void usingDiskKeepsACopyOfMine()
    {
        type("mine");
        QVERIFY(m_journal->flush());
        write(m_today, "theirs");
        type("!");
        QVERIFY(!m_journal->flush());
        m_journal->useDisk();
        const QDir kept(m_dir->filePath(".backups/journal/" + m_today));
        bool found = false;
        for (const QString &name : kept.entryList(QDir::Files)) {
            QFile f(kept.filePath(name));
            found = found || (f.open(QIODevice::ReadOnly) && f.readAll() == "mine!");
        }
        QVERIFY(found);
    }
    void unusableDiskFileNeverReplacesMine()
    {
        type("mine");
        QVERIFY(m_journal->flush());
        write(m_today, "\xff\xfe broken");
        type("!");
        QVERIFY(!m_journal->flush());
        m_journal->useDisk();
        QCOMPARE(m_journal->state(), JournalController::Conflict);
        QCOMPARE(shown(), QStringLiteral("mine!"));
        m_journal->keepMine();
        QCOMPARE(onDisk(m_today), QByteArray("mine!"));
    }
    void vanishedFileKeepsTheTextOnScreen()
    {
        type("only copy");
        QVERIFY(m_journal->flush());
        QVERIFY(QFile::remove(path(m_today)));
        m_journal->refresh();
        QCOMPARE(m_journal->state(), JournalController::Conflict);
        QCOMPARE(shown(), QStringLiteral("only copy"));
        m_journal->keepMine();
        QCOMPARE(m_journal->state(), JournalController::Saved);
        QCOMPARE(onDisk(m_today), QByteArray("only copy"));
    }
    void folderDoesNotSwitchWithUnsavedText()
    {
        QTemporaryDir other;
        type("mine");
        QVERIFY(m_journal->flush());
        write(m_today, "theirs");
        type("!");
        m_journal->setFolder(folderIn(other));
        QCOMPARE(m_journal->state(), JournalController::Conflict);
        QCOMPARE(shown(), QStringLiteral("mine!"));
    }
    void daysDifferingOnlyInSpacesDoNotMix()
    {
        write("2020-01-02", "a\xc2\xa0" "b");
        write("2020-01-03", "a b");
        QVERIFY(m_journal->open("2020-01-02"));
        QVERIFY(m_journal->open("2020-01-03"));
        type("!");
        QVERIFY(m_journal->flush());
        QCOMPARE(onDisk("2020-01-03"), QByteArray("a b!"));
    }
    void refreshPicksUpOutsideEdits()
    {
        type("mine");
        QVERIFY(m_journal->flush());
        write(m_today, "edited elsewhere");
        m_journal->refresh();
        QCOMPARE(shown(), QStringLiteral("edited elsewhere"));
        type("!");
        QVERIFY(m_journal->flush());
    }
    void failedSaveKeepsTextAndRecovers()
    {
        QFile::setPermissions(m_dir->path(), QFile::ReadOwner | QFile::ExeOwner);
        type("precious");
        QTRY_COMPARE_WITH_TIMEOUT(m_journal->state(), JournalController::SaveFailed, 2000);
        QVERIFY(!m_journal->message().isEmpty());
        QVERIFY(!m_journal->step(-1));
        QCOMPARE(shown(), QStringLiteral("precious"));
        QFile::setPermissions(m_dir->path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(m_journal->flush());
        QCOMPARE(onDisk(m_today), QByteArray("precious"));
    }
    void unreadableEntryIsLeftAlone()
    {
        write("2020-01-02", "\xff\xfe broken");
        QVERIFY(m_journal->open("2020-01-02"));
        QCOMPARE(m_journal->state(), JournalController::Unreadable);
        type("x");
        QVERIFY(m_journal->openToday());
        QCOMPARE(onDisk("2020-01-02"), QByteArray("\xff\xfe broken"));
        type("fine again");
        QVERIFY(m_journal->flush());
        QCOMPARE(onDisk(m_today), QByteArray("fine again"));
    }
    void listsContinue()
    {
        type("- milk");
        press(Qt::Key_Return);
        type("eggs");
        QCOMPARE(shown(), QStringLiteral("- milk\n- eggs"));
        press(Qt::Key_Return);
        press(Qt::Key_Return);
        type("done");
        QVERIFY(shown().startsWith("- milk\n- eggs\n"));
        QVERIFY(shown().endsWith("\ndone"));
        QVERIFY(!shown().contains("- done"));
    }
    void listKeysReachTheEditor()
    {
        type("1. one");
        press(Qt::Key_Return);
        type("two");
        QCOMPARE(shown(), QStringLiteral("1. one\n2. two"));
        press(Qt::Key_Tab);
        QVERIFY(shown().contains("\n   "));
        press(Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(shown(), QStringLiteral("1. one\n2. two"));
        press(Qt::Key_Return, Qt::ShiftModifier);
        type("plain");
        QCOMPARE(shown(), QStringLiteral("1. one\n2. two\nplain"));
        QVERIFY(m_journal->flush());
        QCOMPARE(onDisk(m_today), QByteArray("1. one\n2. two\nplain"));
    }
    void switchingFolderSavesThenShowsTheOther()
    {
        QTemporaryDir other;
        type("old place");
        m_journal->setFolder(folderIn(other)); // not even flushed first
        QCOMPARE(onDisk(m_today), QByteArray("old place"));
        QCOMPARE(shown(), QString());
        QVERIFY(m_journal->daysWithEntries().isEmpty());
        type("new place");
        QVERIFY(m_journal->flush());
        QCOMPARE(onDisk(m_today), QByteArray("old place"));
        QFile f(other.filePath("journal/" + m_today + "/entry.md"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("new place"));
        m_journal->setFolder(folderIn(*m_dir));
        QCOMPARE(shown(), QStringLiteral("old place"));
    }
    void missingChosenFolderIsNotAFreshStart()
    {
        DataFolder gone{m_dir->filePath("unplugged"), m_dir->filePath("unplugged/.backups"), true};
        m_journal->setFolder(gone);
        QCOMPARE(m_journal->state(), JournalController::Unreadable);
        QVERIFY(!m_journal->message().isEmpty());
        type("x");
        QVERIFY(m_journal->step(-1));
        QVERIFY(!QFileInfo::exists(gone.entries));
        // Back again, and refreshed by returning to the window.
        QDir().mkpath(gone.entries);
        m_journal->refresh();
        QCOMPARE(m_journal->state(), JournalController::Saved);
        type("plugged in");
        QVERIFY(m_journal->flush());
    }
    void changingLookNeverChangesText()
    {
        type("# Title");
        press(Qt::Key_Return);
        type("- item");
        QVERIFY(m_journal->flush());
        const QFileInfo before(path(m_today));
        const QDateTime modified = before.lastModified();
        QSignalSpy shownAgain(m_journal.get(), &JournalController::entryShown);
        m_journal->markdown()->setLineHeight(45);
        m_journal->markdown()->setTextSize(26);
        m_journal->markdown()->setColors(Qt::green, Qt::blue);
        QTest::qWait(700);
        QCOMPARE(m_journal->state(), JournalController::Saved);
        QCOMPARE(QFileInfo(path(m_today)).lastModified(), modified);
        QCOMPARE(shownAgain.count(), 0);
        QCOMPARE(m_editor->property("contentHeight").toInt(), 90);
        press(Qt::Key_Return);
        type("next");
        QCOMPARE(shown(), QStringLiteral("# Title\n- item\n- next"));
        QCOMPARE(m_editor->property("contentHeight").toInt(), 135);
    }
    void changingTheFontIsNotAnEdit()
    {
        type("# Title");
        press(Qt::Key_Return);
        type("some words");
        QVERIFY(m_journal->flush());
        const QDateTime modified = QFileInfo(path(m_today)).lastModified();
        m_journal->markdown()->setCaret(4);
        QSignalSpy edited(m_journal->markdown(), &MarkdownEditor::edited);
        // As WritingArea does it: the family and size of the text, then the headings.
        for (const auto &[family, size] : {std::pair{"Liberation Serif", 30}, std::pair{"monospace", 20}}) {
            QFont font(QString::fromLatin1(family));
            font.setPixelSize(size);
            m_editor->setProperty("font", font);
            m_journal->markdown()->setTextSize(size);
            QCOMPARE(m_editor->property("contentHeight").toInt(), 76); // lines stay 38 tall
        }
        QTest::qWait(700);
        QCOMPARE(edited.count(), 0);
        QCOMPARE(m_journal->state(), JournalController::Saved);
        QCOMPARE(QFileInfo(path(m_today)).lastModified(), modified);
        QCOMPARE(m_journal->markdown()->caret(), 4);
        // The next undo takes back writing, not the font.
        press(Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(shown() != QStringLiteral("# Title\nsome words"));
        QCOMPARE(m_editor->property("font").value<QFont>().pixelSize(), 20);
    }
    void returningToTheWindowKeepsThePlace()
    {
        type("text");
        QVERIFY(m_journal->flush());
        QSignalSpy shownAgain(m_journal.get(), &JournalController::entryShown);
        m_editor->setProperty("cursorPosition", 2);
        m_journal->refresh();
        QCOMPARE(shownAgain.count(), 0);
        QCOMPARE(m_editor->property("cursorPosition").toInt(), 2);
    }
    void noWritingAhead()
    {
        const QString tomorrow = QDate::currentDate().addDays(1).toString(Qt::ISODate);
        QVERIFY(!m_journal->canGoForward());
        QVERIFY(!m_journal->step(1));
        QVERIFY(!m_journal->open(tomorrow));
        QCOMPARE(m_journal->day(), m_today);
        QVERIFY(m_journal->step(-1));
        QVERIFY(m_journal->canGoForward());
        QVERIFY(m_journal->step(1));
        QCOMPARE(m_journal->day(), m_today);
        // One that already exists is not locked away.
        write(tomorrow, "from a wrong clock");
        start();
        QVERIFY(m_journal->canGoForward());
        QVERIFY(m_journal->step(1));
        QCOMPARE(shown(), QStringLiteral("from a wrong clock"));
    }
    void previewShowsUnsavedText()
    {
        write("2020-01-02", "# Old");
        type("fresh");
        QCOMPARE(m_journal->preview(m_today), QStringLiteral("fresh"));
        QCOMPARE(m_journal->preview("2020-01-02"), QStringLiteral("# Old"));
        QCOMPARE(m_journal->preview("1999-01-01"), QString());
        QCOMPARE(m_journal->preview("nonsense"), QString());
    }
    void closingSaves()
    {
        type("last words");
        m_journal.reset();
        QCOMPARE(onDisk(m_today), QByteArray("last words"));
    }
};

QTEST_MAIN(TestJournalController)
#include "test_journalcontroller.moc"
