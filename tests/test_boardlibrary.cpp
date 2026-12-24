#include "app/pagelist.h"
#include "board/boardlibrary.h"
#include "board/pagetitle.h"
#include "board/picturestore.h"
#include "journal/linktext.h"

#include <QAbstractItemModelTester>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <unistd.h>

using namespace scrapbook;

class TestBoardLibrary : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<BoardLibrary> m_library;
    int m_next = 0;
    QQmlEngine m_engine;

    static DataFolder folderIn(const QTemporaryDir &dir)
    {
        return {dir.filePath("boards"), dir.filePath(".backups/boards"), false};
    }
    QString path(const QString &id) const { return m_dir->filePath("boards/" + id + ".json"); }
    void write(const QString &id, const QByteArray &data)
    {
        QDir().mkpath(m_dir->filePath("boards"));
        QFile f(path(id));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    BoardStore::Loaded onDisk(const QString &id) const { return BoardStore(folderIn(*m_dir)).load(id); }
    BoardDocument *doc() { return m_library->document(); }
    Element draw()
    {
        Element e;
        e.id = QStringLiteral("e%1").arg(++m_next);
        e.type = Element::Rect;
        e.pos = {double(m_next), 0};
        e.size = {10, 10};
        doc()->add({e});
        return e;
    }
    // A saved board with one rectangle; it is left open.
    QString made(const QString &name = {})
    {
        if (!m_library->newBoard())
            return {};
        draw();
        if (!name.isEmpty())
            m_library->rename(m_library->boardId(), name);
        return m_library->flush() ? m_library->boardId() : QString();
    }
    void change(const QString &id, const QString &name) // by another program
    {
        BoardStore other(folderIn(*m_dir));
        auto loaded = other.load(id);
        loaded.board.name = name;
        QCOMPARE(other.save(loaded.board, loaded.fingerprint).status, WriteResult::Saved);
    }
    QStringList names() const
    {
        QStringList all;
        for (int i = 0; i < m_library->rowCount(); ++i)
            all.append(m_library->index(i).data(BoardLibrary::NameRole).toString());
        return all;
    }
    int backups() const { return int(QDir(m_dir->filePath(".backups/boards")).entryList(QDir::Files).size()); }

private slots:
    void initTestCase()
    {
        static QTemporaryDir home; // keeps the user's real trash out of this
        qputenv("XDG_DATA_HOME", home.path().toUtf8());
    }
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_library = std::make_unique<BoardLibrary>(folderIn(*m_dir), nullptr);
        new QAbstractItemModelTester(m_library.get(), QAbstractItemModelTester::FailureReportingMode::QtTest, m_library.get());
    }
    void cleanup() { m_library.reset(); }

    // A real TextEdit holding the notes, as in the app.
    std::unique_ptr<QQuickItem> notesEditor()
    {
        QQmlComponent component(&m_engine);
        component.setData("import QtQuick\nTextEdit { width: 300; height: 300; wrapMode: TextEdit.Wrap }", {});
        std::unique_ptr<QQuickItem> item(qobject_cast<QQuickItem *>(component.create()));
        m_library->notes()->setItem(item.get());
        return item;
    }
    // The notes without their title line.
    static QString body(const QString &notes)
    {
        return notes.startsWith("# ") ? notes.section(u'\n', 1) : notes;
    }
    static QString body(QQuickItem *item) { return body(item->property("text").toString()); }
    static void typeInto(QQuickItem *item, const QString &text)
    {
        QMetaObject::invokeMethod(item, "insert", item->property("length").toInt(), text);
    }
    void notesAreSavedAndStayWithTheirPage()
    {
        const auto item = notesEditor();
        const QString a = m_library->boardId();
        typeInto(item.get(), "first page");
        QCOMPARE(m_library->state(), BoardLibrary::Unsaved);
        QTRY_COMPARE_WITH_TIMEOUT(m_library->state(), BoardLibrary::Saved, 3000);
        QCOMPARE(body(onDisk(a).board.notes), "first page");
        typeInto(item.get(), "!");
        QVERIFY(m_library->newBoard()); // saves first
        QCOMPARE(body(onDisk(a).board.notes), "first page!");
        QCOMPARE(body(item.get()), QString());
        const QString b = m_library->boardId();
        typeInto(item.get(), "second");
        draw();
        QVERIFY(m_library->openBoard(a));
        QCOMPARE(body(item.get()), "first page!");
        QCOMPARE(body(onDisk(b).board.notes), "second");
        QCOMPARE(onDisk(b).board.elements.size(), 1);
        QVERIFY(m_library->rename(b, "B").isEmpty()); // a page that is not open
        QCOMPARE(body(onDisk(b).board.notes), "second");
        m_library->notes()->setItem(nullptr);
    }
    void theTitleIsTheName()
    {
        const auto item = notesEditor();
        const QString name = m_library->name();
        QCOMPARE(item->property("text").toString(), "# " + name + "\n");
        QCOMPARE(item->property("cursorPosition").toInt(), name.size() + 3); // below it
        QVERIFY(m_library->flush());
        QCOMPARE(m_library->rowCount(), 0); // a title alone is still a blank page
        typeInto(item.get(), "thought");
        QMetaObject::invokeMethod(item.get(), "insert", 2, QStringLiteral("My "));
        QCOMPARE(m_library->name(), "My " + name);
        QVERIFY(m_library->flush());
        const QString id = m_library->boardId();
        QCOMPARE(onDisk(id).board.name, "My " + name);
        QCOMPARE(names(), QStringList{"My " + name});
        // The other way round, with the caret staying in its word.
        const int fromEnd = item->property("length").toInt() - item->property("cursorPosition").toInt();
        QCOMPARE(m_library->rename(id, "Trip"), QString());
        QCOMPARE(item->property("text").toString(), "# Trip\nthought");
        QCOMPARE(item->property("length").toInt() - item->property("cursorPosition").toInt(), fromEnd);
        QCOMPARE(onDisk(id).board.notes, "# Trip\nthought");
        QMetaObject::invokeMethod(item.get(), "undo");
        QCOMPARE(m_library->name(), "My " + name);
        // Emptied, the page keeps a name, and gets its title back when next opened.
        QMetaObject::invokeMethod(item.get(), "remove", 0, item->property("length").toInt() - 7);
        QCOMPARE(m_library->name(), "Trip");
        QCOMPARE(item->property("text").toString(), "thought");
        QVERIFY(m_library->newBoard());
        QVERIFY(m_library->openBoard(id));
        QCOMPARE(item->property("text").toString(), "# Trip\nthought");
        // Renamed from the list while another page is open.
        QVERIFY(m_library->newBoard());
        typeInto(item.get(), "x");
        QCOMPARE(m_library->rename(id, "Journey"), QString());
        QVERIFY(m_library->openBoard(id));
        QCOMPARE(m_library->name(), "Journey");
        QCOMPARE(item->property("text").toString(), "# Journey\nthought");
        m_library->notes()->setItem(nullptr);
    }
    void aNewPageGivenATitleIsKept()
    {
        const auto item = notesEditor();
        QCOMPARE(m_library->rename(m_library->boardId(), "Named"), QString());
        QVERIFY(m_library->newBoard());
        QCOMPARE(names(), QStringList{"Named"});
        m_library->notes()->setItem(nullptr);
    }
    void olderPagesGetTheirTitle_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("notes");
        QTest::addColumn<QString>("shownName");
        QTest::addColumn<QString>("shownNotes");
        QTest::newRow("no notes") << "Trip" << "" << "Trip" << "# Trip\n";
        QTest::newRow("notes") << "Trip" << "pack" << "Trip" << "# Trip\npack";
        QTest::newRow("date, own heading") << "23 December 2" << "# App idea\nx" << "App idea" << "# App idea\nx";
        QTest::newRow("name, own heading") << "Trip" << "# Packing\nx" << "Trip" << "# Trip\n# Packing\nx";
        QTest::newRow("renamed elsewhere") << "Trip" << "# Monday night 2\nx" << "Trip" << "# Trip\nx";
        QTest::newRow("smaller heading") << "Trip" << "## Part\nx" << "Trip" << "# Trip\n## Part\nx";
        QTest::newRow("no name") << "" << "x" << "" << "x";
        QTest::newRow("only signs") << "**" << "x" << "**" << "x";
        QTest::newRow("signs") << "a **b**" << "x" << "a b" << "# a **b**\nx";
    }
    void olderPagesGetTheirTitle()
    {
        QFETCH(QString, name);
        QFETCH(QString, notes);
        const auto item = notesEditor();
        BoardStore store(folderIn(*m_dir));
        Element e;
        e.id = "e";
        e.type = Element::Rect;
        e.size = {5, 5};
        QCOMPARE(store.save({"old", name, {e}, notes}, {}).status, WriteResult::Saved);
        const QByteArray before = onDisk("old").fingerprint;
        QVERIFY(m_library->openLast("old"));
        QTEST(m_library->name(), "shownName");
        QTEST(item->property("text").toString(), "shownNotes");
        if (!notes.isEmpty() && !notes.startsWith("# Monday")) // places found by search still fit
            QCOMPARE(item->property("text").toString().sliced(m_library->placeOf(0)), notes);
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk("old").fingerprint, before); // only looking
        draw();
        QVERIFY(m_library->flush());
        QTEST(onDisk("old").board.name, "shownName");
        QTEST(onDisk("old").board.notes, "shownNotes");
        QCOMPARE(m_library->placeOf(3), 3);
        m_library->notes()->setItem(nullptr);
    }
    void automaticNames()
    {
        const auto at = [](int day, int hour) { return automaticName(QDateTime(QDate(2026, 12, day), QTime(hour, 5))); };
        const QString wednesday = QLocale().dayName(3), thursday = QLocale().dayName(4);
        QCOMPARE(at(23, 9), wednesday + " morning");
        QCOMPARE(at(23, 12), wednesday + " afternoon");
        QCOMPARE(at(23, 18), wednesday + " evening");
        QCOMPARE(at(23, 23), wednesday + " night");
        QCOMPARE(at(24, 2), wednesday + " night"); // not yet Thursday to whoever is up
        QCOMPARE(at(24, 5), thursday + " morning");
        QVERIFY(isAutomatic(wednesday + " night 12"));
        QVERIFY(!isAutomatic(wednesday + " nights"));
        QVERIFY(!isAutomatic("30 days"));
    }
    void openingAPageIsNotAnEdit()
    {
        write("p", "{\n  \"version\": 2,\n  \"name\": \"P\",\n  \"notes\": \"a\\r\\nb\\u00a0c\",\n  \"elements\": []\n}\n");
        const auto item = notesEditor();
        const QByteArray before = onDisk("p").fingerprint;
        QVERIFY(m_library->openLast("p"));
        QTest::qWait(700);
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk("p").fingerprint, before);
        m_library->notes()->setItem(nullptr);
    }
    void attachingTheEditorLateIsNotAnEdit()
    {
        write("p", "{\n  \"version\": 2,\n  \"name\": \"P\",\n  \"notes\": \"a\\r\\nb\",\n  \"elements\": []\n}\n");
        QVERIFY(m_library->openLast("p"));
        const QByteArray before = onDisk("p").fingerprint;
        const auto item = notesEditor(); // as the app does at startup
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk("p").fingerprint, before);
        typeInto(item.get(), "!"); // while real edits still count
        QVERIFY(m_library->flush());
        QCOMPARE(body(onDisk("p").board.notes), "a\nb!");
        m_library->notes()->setItem(nullptr);
    }
    // A page with only notes, as another program or an earlier day would leave it.
    void put(const QString &id, const QString &name, const QString &notes, const PageLinks &links = {})
    {
        BoardStore other(folderIn(*m_dir));
        const auto old = other.load(id);
        QCOMPARE(other.save({id, name, {}, "# " + name + "\n" + notes, links}, old.fingerprint).status, WriteResult::Saved);
        m_library->refresh();
    }
    QStringList linkedFrom() const
    {
        QStringList names;
        for (const QVariant &page : m_library->linkedFrom())
            names.append(page.toMap()["name"].toString());
        names.sort();
        return names;
    }
    QStringList targets(const QString &query) const
    {
        QStringList names;
        for (const QVariant &page : m_library->linkTargets(query))
            names.append((page.toMap()["id"].toString().isEmpty() ? "+" : "") + page.toMap()["name"].toString());
        return names;
    }
    static void press(QQuickItem *item, int key, const QString &text = {}, Qt::KeyboardModifiers mods = {})
    {
        QKeyEvent event(QEvent::KeyPress, key, mods, text);
        QCoreApplication::sendEvent(item, &event);
    }
    static void keys(QQuickItem *item, const QString &text)
    {
        for (const QChar c : text)
            press(item, 0, c);
    }
    static QString textOf(QQuickItem *item) { return item->property("text").toString(); }

    void linksArePickedWhileTyping()
    {
        const auto item = notesEditor();
        MarkdownEditor *notes = m_library->notes();
        put("20261201-090000-aaaa", "Trip plan", "x");
        put("20261202-090000-bbbb", "Budget", "y");
        const QString here = m_library->boardId();
        keys(item.get(), "see [");
        QVERIFY(!notes->linking());
        keys(item.get(), "[");
        QVERIFY(notes->linking());
        QCOMPARE(m_library->linkTargets("").size(), 2);
        keys(item.get(), "tr");
        QCOMPARE(notes->linkQuery(), "tr");
        QCOMPARE(targets("tr"), (QStringList{"Trip plan", "+tr"}));
        QVERIFY(m_library->linkTo("20261201-090000-aaaa"));
        QVERIFY(!notes->linking());
        QCOMPARE(body(item.get()), "see [[Trip plan]]");
        QCOMPARE(notes->caret(), notes->text().size());
        QVERIFY(notes->linkAt(notes->caret())["exists"].toBool());
        QMetaObject::invokeMethod(item.get(), "undo"); // one step
        QCOMPARE(body(item.get()), "see [[tr");
        QVERIFY(!notes->linking());
        QMetaObject::invokeMethod(item.get(), "redo");
        QCOMPARE(body(item.get()), "see [[Trip plan]]");
        QVERIFY(!notes->linking());
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(here).board.links, (PageLinks{{"Trip plan", "20261201-090000-aaaa"}}));
        QVERIFY(m_library->openBoard("20261201-090000-aaaa"));
        QCOMPARE(linkedFrom(), QStringList{onDisk(here).board.name});
        m_library->notes()->setItem(nullptr);
    }
    void typingALinkOut()
    {
        const auto item = notesEditor();
        MarkdownEditor *notes = m_library->notes();
        QSignalSpy closed(notes, &MarkdownEditor::linkClosed);
        put("20261201-090000-aaaa", "Trip", "x");
        keys(item.get(), "[[Trip]");
        QCOMPARE(notes->linkQuery(), "Trip");
        keys(item.get(), "]");
        QVERIFY(!notes->linking());
        QCOMPARE(closed.size(), 1);
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(m_library->boardId()).board.links.value("Trip"), "20261201-090000-aaaa"); // as good as picked
        // What is no link does not begin one.
        for (const QString text : {"[[ -f x", "[[[", "`[[", "[[a["}) {
            notes->load("# t\n");
            keys(item.get(), text);
            QVERIFY2(!notes->linking(), qPrintable(text));
        }
        notes->load("# t\n```\n");
        keys(item.get(), "[[");
        QVERIFY(!notes->linking());
        notes->load("# t\n", true); // nothing can be written here
        keys(item.get(), "[[");
        QVERIFY(!notes->linking());
        m_library->notes()->setItem(nullptr);
    }
    void keysWhileLinking()
    {
        const auto item = notesEditor();
        MarkdownEditor *notes = m_library->notes();
        QSignalSpy moved(notes, &MarkdownEditor::linkMoved), chosen(notes, &MarkdownEditor::linkChosen);
        keys(item.get(), "a[[b");
        press(item.get(), Qt::Key_Return, "\r"); // nothing to pick: an ordinary key
        QCOMPARE(chosen.size(), 0);
        QCOMPARE(body(item.get()), "a[[b\n");
        QVERIFY(!notes->linking());
        keys(item.get(), "[[b");
        notes->setProperty("linkChoices", true);
        press(item.get(), Qt::Key_Down);
        press(item.get(), Qt::Key_Up);
        press(item.get(), Qt::Key_Tab, "\t");
        press(item.get(), Qt::Key_Return, "\r");
        QCOMPARE(moved.size(), 2);
        QCOMPARE(chosen.size(), 2);
        QCOMPARE(body(item.get()), "a[[b\n[[b");
        press(item.get(), Qt::Key_Escape);
        QVERIFY(!notes->linking());
        QCOMPARE(body(item.get()), "a[[b\n[[b");
        keys(item.get(), "c"); // stays closed
        QVERIFY(!notes->linking());
        press(item.get(), Qt::Key_Return, "\r"); // and Return is Return again
        QCOMPARE(chosen.size(), 2);
        QCOMPARE(body(item.get()), "a[[b\n[[bc\n");
        // Moving away or taking the brackets back ends it.
        keys(item.get(), "[[x");
        QVERIFY(notes->linking());
        item->setProperty("cursorPosition", 0);
        QVERIFY(!notes->linking());
        item->setProperty("cursorPosition", notes->text().size());
        keys(item.get(), " [[");
        QVERIFY(notes->linking());
        press(item.get(), Qt::Key_Backspace);
        QVERIFY(!notes->linking());
        m_library->notes()->setItem(nullptr);
    }
    void targetsAreOrderedByUse()
    {
        put("a", "Alpha", "x");
        put("b", "Alphabet", "x");
        put("c", "Gamma [1]", "x");
        QVERIFY(m_library->openBoard("a"));
        QVERIFY(m_library->openBoard("c"));
        QVERIFY(m_library->openBoard("b"));
        QVERIFY(m_library->newBoard());
        QCOMPARE(targets(""), (QStringList{"Alphabet", "Gamma [1]", "Alpha"}));
        QCOMPARE(targets("alpha"), (QStringList{"Alpha", "Alphabet"})); // the exact one first, and no other "alpha"
        QCOMPARE(targets("a [1"), (QStringList{"Gamma [1]", "+a [1"}));
        QCOMPARE(targets("new one"), QStringList{"+new one"});
        QCOMPARE(targets("**"), QStringList()); // no name at all
        QVERIFY(m_library->openBoard("a"));
        QCOMPARE(targets("alpha"), (QStringList{"Alphabet", "+alpha"})); // not to itself
    }
    void aLinkMakesAPage()
    {
        const auto item = notesEditor();
        const QString here = m_library->boardId();
        keys(item.get(), "see [[Next steps");
        QVERIFY(m_library->linkToNew("Next steps"));
        QCOMPARE(m_library->boardId(), here); // still here
        QCOMPARE(body(item.get()), "see [[Next steps]]");
        QVERIFY(m_library->flush());
        const QString made = onDisk(here).board.links.value("Next steps");
        QCOMPARE(onDisk(made).board.notes, "# Next steps\n");
        QCOMPARE(onDisk(made).board.name, "Next steps");
        // The same by following a link that leads nowhere.
        typeInto(item.get(), " [[Later]]");
        QVERIFY(!m_library->notes()->linkAt(m_library->notes()->caret())["exists"].toBool());
        QVERIFY(m_library->followLink("Later"));
        const QString later = m_library->boardId();
        QVERIFY(later != here);
        QCOMPARE(m_library->name(), "Later");
        QCOMPARE(linkedFrom(), QStringList{onDisk(here).board.name});
        QCOMPARE(onDisk(here).board.links.value("Later"), later);
        QCOMPARE(m_library->rename(later, "Much later"), QString());
        QVERIFY(m_library->openBoard(here));
        QCOMPARE(body(item.get()), "see [[Next steps]] [[Much later]]");
        m_library->notes()->setItem(nullptr);
    }
    void linksSurviveRenames()
    {
        const auto item = notesEditor();
        put("20261201-090000-aaaa", "Wednesday evening", "x");
        put("from", "From", "before [[Wednesday evening]] after", {{"Wednesday evening", "20261201-090000-aaaa"}});
        const QByteArray before = onDisk("from").fingerprint;
        QVERIFY(m_library->openBoard("20261201-090000-aaaa"));
        QCOMPARE(linkedFrom(), QStringList{"From"});
        QMetaObject::invokeMethod(item.get(), "insert", 2, QStringLiteral("My ")); // by its title
        QVERIFY(m_library->flush());
        QCOMPARE(linkedFrom(), QStringList{"From"});
        put("20261209-090000-bbbb", "Wednesday evening", "a week later"); // another takes the name
        QCOMPARE(onDisk("from").fingerprint, before); // renaming writes no other file
        QVERIFY(m_library->openBoard("from"));
        QCOMPARE(body(item.get()), "before [[My Wednesday evening]] after");
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QCOMPARE(m_library->placeOf(7), 7);
        const QString inFile = onDisk("from").board.notes;
        const int after = int(inFile.indexOf("after"));
        QCOMPARE(m_library->notes()->text().sliced(m_library->placeOf(after)), "after");
        QTest::qWait(700);
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk("from").fingerprint, before); // looking is not an edit
        typeInto(item.get(), "!");
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk("from").board.notes, "# From\nbefore [[My Wednesday evening]] after!");
        QCOMPARE(onDisk("from").board.links, (PageLinks{{"My Wednesday evening", "20261201-090000-aaaa"}}));
        QCOMPARE(m_library->placeOf(after), after); // the file has the new names now
        QVERIFY(m_library->followLink("My Wednesday evening"));
        QCOMPARE(m_library->boardId(), "20261201-090000-aaaa");
        m_library->notes()->setItem(nullptr);
    }
    void twoPagesOfOneName()
    {
        const auto item = notesEditor();
        put("20261201-090000-aaaa", "Plan", "x");
        put("20261209-090000-bbbb", "Plan", "x");
        QVERIFY(m_library->newBoard());
        const QString here = m_library->boardId();
        keys(item.get(), "[[");
        QVERIFY(m_library->linkTo("20261201-090000-aaaa"));
        QCOMPARE(body(item.get()), "[[Plan]]");
        keys(item.get(), " [[");
        QVERIFY(m_library->linkTo("20261209-090000-bbbb"));
        const QString second = linksIn(m_library->notes()->text()).last().text;
        QVERIFY(second.startsWith("Plan ("));
        keys(item.get(), " [[");
        QVERIFY(m_library->linkTo("20261209-090000-bbbb")); // the same again
        QCOMPARE(linksIn(m_library->notes()->text()).last().text, second);
        QVERIFY(m_library->newBoard());
        QVERIFY(m_library->openBoard(here));
        QCOMPARE(linksIn(m_library->notes()->text()).size(), 3); // unchanged
        QCOMPARE(linksIn(m_library->notes()->text())[1].text, second);
        QVERIFY(m_library->followLink(second));
        QCOMPARE(m_library->boardId(), "20261209-090000-bbbb");
        QVERIFY(m_library->openBoard(here));
        QVERIFY(m_library->followLink("Plan"));
        QCOMPARE(m_library->boardId(), "20261201-090000-aaaa");
        // A link that undo could bring back keeps its text to itself as well.
        QVERIFY(m_library->newBoard());
        keys(item.get(), "[[");
        QVERIFY(m_library->linkTo("20261201-090000-aaaa"));
        QMetaObject::invokeMethod(item.get(), "undo");
        QMetaObject::invokeMethod(item.get(), "undo");
        typeInto(item.get(), "x");
        keys(item.get(), " [[");
        QVERIFY(m_library->linkTo("20261209-090000-bbbb"));
        QCOMPARE(linksIn(m_library->notes()->text()).last().text, second);
        // One written by hand means the page made last; picking the other must not change that.
        QVERIFY(m_library->newBoard());
        typeInto(item.get(), "[[Plan]] ");
        keys(item.get(), "[[");
        QVERIFY(m_library->linkTo("20261201-090000-aaaa"));
        QVERIFY(linksIn(m_library->notes()->text()).last().text.startsWith("Plan ("));
        QVERIFY(m_library->followLink("Plan"));
        QCOMPARE(m_library->boardId(), "20261209-090000-bbbb");
        m_library->notes()->setItem(nullptr);
    }
    void aDeletedTargetIsJustMissing()
    {
        const auto item = notesEditor();
        put("20261201-090000-aaaa", "Plan", "x");
        put("20261209-090000-bbbb", "Plan", "x");
        put("from", "From", "[[Plan]]", {{"Plan", "20261201-090000-aaaa"}});
        QVERIFY(m_library->openBoard("from"));
        const QByteArray before = onDisk("from").fingerprint;
        const int at = int(m_library->notes()->text().indexOf("Plan"));
        QVERIFY(m_library->notes()->linkAt(at)["exists"].toBool());
        QCOMPARE(m_library->trash("20261201-090000-aaaa"), QString());
        QVERIFY(!m_library->notes()->linkAt(at)["exists"].toBool()); // not the other one of that name
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QVERIFY(m_library->flush());
        QVERIFY(m_library->openBoard("20261209-090000-bbbb"));
        QCOMPARE(linkedFrom(), QStringList());
        QVERIFY(m_library->openBoard("from"));
        QCOMPARE(body(item.get()), "[[Plan]]");
        QCOMPARE(onDisk("from").fingerprint, before);
        // Following it makes a new page.
        QVERIFY(m_library->followLink("Plan"));
        QVERIFY(m_library->boardId() != "20261209-090000-bbbb");
        QCOMPARE(onDisk("from").board.links.value("Plan"), m_library->boardId());
        m_library->notes()->setItem(nullptr);
    }
    void lookingAtLinksWritesNothing()
    {
        const auto item = notesEditor();
        put("a", "A", "[[B]] [[nowhere]]");
        put("b", "B", "[[A]]", {{"A", "a"}});
        put("c", "C now", "[[C]]", {{"C", "c"}});
        write("damaged", "{");
        put("d", "D", "[[damaged]]", {{"damaged", "damaged"}});
        QHash<QString, QByteArray> before;
        const auto all = [&] {
            QHash<QString, QByteArray> files;
            const QDir dir(m_dir->filePath("boards"));
            for (const QString &name : dir.entryList(QDir::Files))
                files[name] = readFile(dir.filePath(name)).data;
            return files;
        };
        before = all();
        for (const QString id : {"a", "b", "c", "d", "damaged", "a"}) {
            QVERIFY(m_library->openBoard(id));
            m_library->linkTargets("a");
            m_library->refresh();
        }
        QCOMPARE(linkedFrom(), QStringList{"B"});
        QVERIFY(m_library->followLink("B"));
        QCOMPARE(linkedFrom(), QStringList{"A"}); // by name
        QVERIFY(m_library->openBoard("d"));
        QCOMPARE(body(item.get()), "[[damaged]]"); // not renamed after a file that cannot be read
        QTest::qWait(700);
        QVERIFY(m_library->flush());
        QCOMPARE(all(), before);
        QCOMPARE(backups(), 0);
        m_library->notes()->setItem(nullptr);
    }
    void backlinksFollowOtherPrograms()
    {
        put("a", "A", "x");
        put("b", "B", "x");
        QVERIFY(m_library->openBoard("a"));
        QSignalSpy changed(m_library.get(), &BoardLibrary::linkedFromChanged);
        QCOMPARE(linkedFrom(), QStringList());
        put("b", "B", "now [[A]] and more");
        QCOMPARE(linkedFrom(), QStringList{"B"});
        QCOMPARE(changed.size(), 1);
        put("b", "B two", "now [[A]] and [[a]]");
        QCOMPARE(linkedFrom(), QStringList{"B two"});
        put("b", "B two", "not any more, really");
        QCOMPARE(linkedFrom(), QStringList());
        QCOMPARE(changed.size(), 3);
        // The open page itself, changed on disk along with its links.
        put("a", "A", "to [[old name]] ", {{"old name", "b"}});
        QCOMPARE(m_library->notes()->text(), "# A\nto [[B two]] ");
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
    }
    void droppedPages()
    {
        const auto item = notesEditor();
        MarkdownEditor *notes = m_library->notes();
        put("20261201-090000-aaaa", "Trip", "x");
        const QString title = "# " + m_library->name() + "\n";
        typeInto(item.get(), "one two");
        QVERIFY(m_library->insertLink("20261201-090000-aaaa", int(title.size()) + 4));
        QCOMPARE(body(item.get()), "one [[Trip]] two");
        QMetaObject::invokeMethod(item.get(), "undo"); // one step, apart from the typing before
        QCOMPARE(body(item.get()), "one two");
        QVERIFY(m_library->insertLink("20261201-090000-aaaa", int(title.size()) + 7));
        QCOMPARE(body(item.get()), "one two [[Trip]]");
        QVERIFY(m_library->insertLink("20261201-090000-aaaa", int(title.size()) + 13)); // onto that link
        QCOMPARE(body(item.get()), "one two [[Trip]] [[Trip]]");
        const QString name = m_library->name();
        QVERIFY(m_library->insertLink("20261201-090000-aaaa", 3)); // onto the title, which stays
        QCOMPARE(m_library->name(), name);
        QCOMPARE(body(item.get()), "[[Trip]] one two [[Trip]] [[Trip]]");
        QCOMPARE(notes->caret(), title.size() + 9);
        QVERIFY(!m_library->insertLink("nothing", 5));
        QVERIFY(!m_library->insertLink("../x", 5));
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(m_library->boardId()).board.links, (PageLinks{{"Trip", "20261201-090000-aaaa"}}));
        notes->load("# Only a title");
        QVERIFY(m_library->insertLink("20261201-090000-aaaa", 14));
        QCOMPARE(notes->text(), "# Only a title\n[[Trip]]");
        m_library->notes()->setItem(nullptr);
    }
    void awkwardNamesAsLinks()
    {
        const auto item = notesEditor();
        const QStringList names{"a [[b]] c", "x ]] y", "p | q", "[1] *two* _three_", "say \"hi\" \\", "बुधबार 🙂"};
        for (int i = 0; i < names.size(); ++i)
            write(QString("p%1").arg(i), QJsonDocument(QJsonObject{{"version", 2}, {"name", names[i]}, {"notes", "x"}, {"elements", QJsonArray()}}).toJson());
        m_library->refresh();
        const QString here = m_library->boardId();
        for (int i = 0; i < names.size(); ++i) {
            keys(item.get(), " [[");
            QVERIFY(m_library->linkTo(QString("p%1").arg(i)));
        }
        const QString text = m_library->notes()->text();
        const auto links = linksIn(text);
        QCOMPARE(links.size(), names.size());
        QVERIFY(m_library->flush());
        for (int i = 0; i < names.size(); ++i) {
            QVERIFY(m_library->openBoard(here));
            QCOMPARE(m_library->notes()->text(), text);
            QVERIFY(m_library->followLink(links[i].text));
            QCOMPARE(m_library->boardId(), QString("p%1").arg(i));
        }
        m_library->notes()->setItem(nullptr);
    }
    void editingALinkAndBack()
    {
        const auto item = notesEditor();
        put("20261201-090000-aaaa", "Trip", "x");
        put("20261202-090000-bbbb", "Trips", "x");
        put("20261209-090000-cccc", "Trip", "x");
        put("from", "From", "[[Trip]]", {{"Trip", "20261201-090000-aaaa"}});
        QVERIFY(m_library->openBoard("from"));
        const QByteArray before = onDisk("from").fingerprint;
        QMetaObject::invokeMethod(item.get(), "insert", 13, QStringLiteral("s"));
        QCOMPARE(body(item.get()), "[[Trips]]");
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk("from").board.links, PageLinks()); // another link, by name
        QMetaObject::invokeMethod(item.get(), "undo");
        QCOMPARE(body(item.get()), "[[Trip]]");
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk("from").fingerprint, before); // it still knows which one it was
        // Picked and undone again before anything was saved: no edit at all.
        keys(item.get(), " ");
        QMetaObject::invokeMethod(item.get(), "undo");
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        m_library->notes()->setItem(nullptr);
    }
    void linksStayPutWhenSavingFails()
    {
        const auto item = notesEditor();
        put("a", "A", "x");
        put("b", "B", "[[A]] [[None]]");
        QVERIFY(m_library->openBoard("b"));
        typeInto(item.get(), " mine");
        change("b", "Theirs");
        const QString mine = m_library->notes()->text();
        QVERIFY(!m_library->followLink("A"));
        QCOMPARE(m_library->boardId(), "b");
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        QCOMPARE(m_library->notes()->text(), mine);
        const int pages = m_library->rowCount();
        QVERIFY(!m_library->followLink("None")); // nor is a page made
        QCOMPARE(m_library->rowCount(), pages);
        m_library->keepMine();
        // A page that cannot be made is said to be so, and nothing is lost.
        const QString boards = m_dir->filePath("boards");
        QVERIFY(QFile::setPermissions(boards, QFile::ReadOwner | QFile::ExeOwner));
        const bool followed = m_library->followLink("None");
        QVERIFY(QFile::setPermissions(boards, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(!followed);
        QCOMPARE(m_library->boardId(), "b");
        QVERIFY(m_library->linkProblem().contains("None"));
        QCOMPARE(m_library->notes()->text(), mine);
        QVERIFY(m_library->followLink("None"));
        QCOMPARE(m_library->linkProblem(), QString());
        m_library->notes()->setItem(nullptr);
    }
    void copiesKeepTheirLinks()
    {
        const auto item = notesEditor();
        put("20261201-090000-aaaa", "Now this", "x");
        put("20261209-090000-bbbb", "Was that", "another page that has the old name");
        put("from", "From", "[[Was that]] and [[by hand]]", {{"Was that", "20261201-090000-aaaa"}});
        const QByteArray before = onDisk("from").fingerprint;
        QCOMPARE(m_library->duplicate("from"), QString());
        const QString copy = m_library->boardId();
        QVERIFY(copy != "from");
        QCOMPARE(item->property("text").toString(), "# From copy\n[[Now this]] and [[by hand]]");
        QCOMPARE(onDisk(copy).board.links, (PageLinks{{"Was that", "20261201-090000-aaaa"}})); // as in the file
        QCOMPARE(onDisk("from").fingerprint, before);
        QVERIFY(m_library->followLink("Now this"));
        QCOMPARE(m_library->boardId(), "20261201-090000-aaaa");
        QCOMPARE(linkedFrom(), (QStringList{"From", "From copy"}));
        m_library->notes()->setItem(nullptr);
    }
    void linksInATitle()
    {
        const auto item = notesEditor();
        put("a", "A", "x");
        PageList list;
        list.setLibrary(m_library.get());
        keys(item.get(), "words");
        QMetaObject::invokeMethod(item.get(), "remove", 2, 2 + int(m_library->name().size()));
        item->setProperty("cursorPosition", 2);
        keys(item.get(), "on [[");
        QVERIFY(m_library->linkTo("a"));
        QCOMPARE(m_library->notes()->text(), "# on [[A]]\nwords");
        QCOMPARE(m_library->name(), "on A"); // the page's name has no brackets
        QVERIFY(m_library->flush());
        const QString id = m_library->boardId();
        QCOMPARE(list.index(list.rowOf(id)).data(PageList::NameRole).toString(), "on A");
        QCOMPARE(m_library->rename("a", "B"), QString());
        QVERIFY(m_library->openBoard("a"));
        QCOMPARE(linkedFrom(), QStringList{"on A"});
        QVERIFY(m_library->openBoard(id));
        QCOMPARE(m_library->name(), "on A"); // it is not renamed along with the other
        QVERIFY(m_library->followLink("A"));
        QCOMPARE(m_library->boardId(), "a");
        m_library->notes()->setItem(nullptr);
    }
    void linksInAVeryLongPage()
    {
        const auto item = notesEditor();
        put("a", "A", "x");
        QString text;
        for (int i = 0; i < 1000; ++i)
            text += QString("Some words about [[A]] and other things, line %1\n").arg(i);
        put("long", "Long", text, {{"A", "a"}});
        QVERIFY(m_library->openBoard("long"));
        QElapsedTimer clock;
        clock.start();
        for (int i = 0; i < 100; ++i)
            keys(item.get(), "x");
        qInfo("a key in a page with 1,000 links: %.2f ms", double(clock.nsecsElapsed()) / 1e8);
        m_library->notes()->setItem(nullptr);
    }
    void notesOutliveTheirEditor()
    {
        auto item = notesEditor();
        typeInto(item.get(), "kept");
        item.reset(); // as when the window goes first
        const QString id = m_library->boardId();
        m_library.reset();
        QCOMPARE(body(onDisk(id).board.notes), "kept");
    }
    void changedElsewhereWhileWriting()
    {
        const auto item = notesEditor();
        typeInto(item.get(), "mine");
        QVERIFY(m_library->flush());
        const QString id = m_library->boardId();
        change(id, "theirs");
        typeInto(item.get(), " more");
        QVERIFY(!m_library->flush());
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        QCOMPARE(body(item.get()), "mine more");
        m_library->useDisk();
        QCOMPARE(body(item.get()), "mine");
        bool kept = false; // what was replaced is among the backups
        const QDir dir(m_dir->filePath(".backups/boards"));
        for (const QString &name : dir.entryList(QDir::Files)) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::ReadOnly));
            kept |= f.readAll().contains("mine more");
        }
        QVERIFY(kept);
        m_library->notes()->setItem(nullptr);
    }
    void aWrittenPageWhoseFileVanishedIsKept()
    {
        const auto item = notesEditor();
        typeInto(item.get(), "only copy");
        QVERIFY(m_library->flush());
        QVERIFY(QFile::remove(path(m_library->boardId())));
        m_library->refresh();
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        QCOMPARE(body(item.get()), "only copy");
        m_library->keepMine();
        QCOMPARE(body(onDisk(m_library->boardId()).board.notes), "only copy");
        m_library->notes()->setItem(nullptr);
    }
    void damagedPagesCannotBeWrittenOn()
    {
        write("bad", "{ nonsense");
        const auto item = notesEditor();
        QVERIFY(m_library->openBoard("bad"));
        QVERIFY(item->property("readOnly").toBool());
        QVERIFY(m_library->newBoard());
        QVERIFY(!item->property("readOnly").toBool());
        m_library->notes()->setItem(nullptr);
    }
    void leafingFollowsTheOrderPagesWereMade()
    {
        const auto page = [](const char *name) {
            return QByteArray("{\"version\":1,\"name\":\"") + name + "\",\"elements\":[{\"id\":\"a\",\"type\":\"rect\",\"x\":0,\"y\":0,\"w\":5,\"h\":5}]}";
        };
        write("20260103-100000-aaaa", page("third"));
        write("20260101-100000-aaaa", page("first")); // changed last, made first
        write("20260102-100000-aaaa", page("second"));
        m_library->refresh();
        QVERIFY(m_library->hasOlder()); // from a blank new page
        QVERIFY(!m_library->hasNewer());
        QVERIFY(m_library->step(-1));
        QCOMPARE(m_library->name(), "third");
        QVERIFY(m_library->step(-1));
        QCOMPARE(m_library->name(), "second");
        QVERIFY(m_library->hasNewer());
        QVERIFY(m_library->step(-1));
        QCOMPARE(m_library->name(), "first");
        QVERIFY(!m_library->hasOlder());
        QVERIFY(!m_library->step(-1));
        QVERIFY(m_library->step(1));
        QCOMPARE(m_library->name(), "second");
    }
    void halfTypedTextIsSavedToo()
    {
        Element e;
        e.id = "draft1";
        e.type = Element::Text;
        e.text = "half a tho";
        e.size = {80, 30};
        doc()->setDraft(e);
        QCOMPARE(m_library->state(), BoardLibrary::Unsaved);
        QTRY_COMPARE_WITH_TIMEOUT(m_library->state(), BoardLibrary::Saved, 3000);
        const auto saved = onDisk(m_library->boardId()).board.elements;
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved[0].text, "half a tho");
        QVERIFY(doc()->isEmpty()); // still only a draft here
        QVERIFY(!doc()->canUndo());
        // Another program changes the file: never at the cost of the draft.
        QFile f(path(m_library->boardId()));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QByteArray changed = f.readAll().replace("half a tho", "something else");
        f.close();
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(changed) == changed.size());
        f.close();
        m_library->refresh();
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        QVERIFY(doc()->hasDraft());
        m_library->keepMine();
        QCOMPARE(onDisk(m_library->boardId()).board.elements[0].text, "half a tho");
        doc()->setDraft(std::nullopt); // given up
        QVERIFY(m_library->flush());
        QVERIFY(onDisk(m_library->boardId()).board.elements.isEmpty());
    }
    void heldListDoesNotMove()
    {
        const QString a = made("A");
        draw();
        const QString b = made("B");
        draw();
        QVERIFY(m_library->flush());
        const QStringList before = names();
        m_library->setHoldList(true);
        QVERIFY(m_library->openBoard(a));
        draw();
        QVERIFY(m_library->flush());
        QCOMPARE(names(), before);
        m_library->setHoldList(false);
        QCOMPARE(names().first(), QStringLiteral("A"));
    }
    void undoSurvivesSwitchingBoards()
    {
        draw();
        const auto drawn = doc()->elements();
        const QString first = m_library->boardId();
        QVERIFY(m_library->newBoard());
        QVERIFY(!doc()->canUndo()); // not the other board's
        draw();
        const QString second = m_library->boardId();
        QVERIFY(m_library->openBoard(first));
        QCOMPARE(doc()->elements(), drawn);
        QVERIFY(doc()->canUndo());
        doc()->undo();
        QVERIFY(doc()->isEmpty());
        QVERIFY(m_library->flush());
        QVERIFY(m_library->openBoard(second));
        QVERIFY(m_library->openBoard(first));
        QVERIFY(doc()->canRedo());
        doc()->redo();
        QCOMPARE(doc()->elements(), drawn);
    }
    void blankBoardsLeaveNothingBehind()
    {
        QCOMPARE(m_library->name(), automaticName(QDateTime::currentDateTime()));
        QVERIFY(m_library->newBoard());
        QVERIFY(m_library->openLast("nope"));
        QCOMPARE(m_library->rowCount(), 0);
        draw();
        doc()->undo();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        m_library.reset();
        QVERIFY(QDir(m_dir->path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }
    void namesByDate()
    {
        const QString day = automaticName(QDateTime::currentDateTime());
        made();
        QCOMPARE(m_library->name(), day);
        made();
        QCOMPARE(m_library->name(), day + " 2");
        made();
        QCOMPARE(m_library->name(), day + " 3");
        QCOMPARE(m_library->rowCount(), 3);
    }
    void savesInTheBackground()
    {
        draw();
        const QString id = m_library->boardId();
        QCOMPARE(m_library->state(), BoardLibrary::Unsaved);
        QTRY_COMPARE_WITH_TIMEOUT(m_library->state(), BoardLibrary::Saved, 3000);
        QCOMPARE(onDisk(id).board.elements, doc()->elements());
        QCOMPARE(m_library->rowCount(), 1);
        QCOMPARE(m_library->index(0).data(BoardLibrary::GroupRole).toString(), "today");
        QVERIFY(m_library->index(0).data(BoardLibrary::CurrentRole).toBool());
    }
    void savesWhileDrawingNonStop()
    {
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < 1500) {
            draw();
            QTest::qWait(30);
        }
        QVERIFY(onDisk(m_library->boardId()).board.elements.size() > 5);
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(m_library->boardId()).board.elements, doc()->elements());
    }
    void undoingToTheSavedStateIsNotAnEdit()
    {
        const QString id = made();
        const QByteArray before = onDisk(id).fingerprint;
        draw();
        QCOMPARE(m_library->state(), BoardLibrary::Unsaved);
        doc()->undo();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QCOMPARE(onDisk(id).fingerprint, before);
    }
    void openingDoesNotRewrite()
    {
        // Laid out by hand, with more decimals than we keep.
        const QByteArray file = "{\"elements\":[{\"id\":\"a\",\"type\":\"rect\",\"x\":0.12345,\"y\":1,\"w\":5,\"h\":5}],"
                                "\"name\":\"Hand\",\"version\":1}";
        write("hand", file);
        QVERIFY(m_library->openLast({}));
        QCOMPARE(m_library->name(), "Hand");
        QTest::qWait(700);
        QVERIFY(m_library->flush());
        m_library->refresh();
        QVERIFY(m_library->newBoard());
        QFile f(path("hand"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), file);
    }
    void eachBoardKeepsItsOwn()
    {
        const QString a = made("A");
        draw();
        const auto drawnOnA = doc()->elements();
        const QString b = made("B"); // saves A first
        QCOMPARE(onDisk(a).board.elements, drawnOnA);
        QVERIFY(!doc()->canUndo() || doc()->elements().size() == 1);
        QVERIFY(m_library->openBoard(a));
        QCOMPARE(doc()->elements(), drawnOnA);
        QVERIFY(doc()->canUndo()); // A's own history, kept while B was open
        QCOMPARE(names(), (QStringList{"B", "A"}));
        QVERIFY(!m_library->openBoard("../secret"));
        QVERIFY(!m_library->openBoard("nothing"));
        QCOMPARE(m_library->boardId(), a);
        QVERIFY(m_library->openLast(b));
        QCOMPARE(m_library->boardId(), b);
        QVERIFY(m_library->openLast("nothing"));
        QCOMPARE(m_library->boardId(), b); // the newest
    }
    void emptiedBoardIsSavedAndUndoable()
    {
        const QString id = made();
        doc()->remove({doc()->elements().first().id});
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(id).status, ReadResult::Ok);
        QVERIFY(onDisk(id).board.elements.isEmpty());
        doc()->undo();
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(id).board.elements.size(), 1);
        QVERIFY(backups() >= 1);
    }
    void undoneWhileBeingSaved()
    {
        draw();
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(path(m_library->boardId())), 3000);
        doc()->undo(); // the first save may not have been noticed yet
        QVERIFY(m_library->flush());
        QVERIFY(onDisk(m_library->boardId()).board.elements.isEmpty());
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
    }
    void renaming()
    {
        const QString a = made("A");
        const QString b = made("B");
        QCOMPARE(m_library->rename(b, "  Bee \n two "), QString());
        QCOMPARE(m_library->name(), "Bee two");
        QCOMPARE(onDisk(b).board.name, "Bee two");
        QCOMPARE(m_library->rename(a, "Ay"), QString());
        QCOMPARE(onDisk(a).board.name, "Ay");
        QCOMPARE(onDisk(a).board.elements.size(), 1);
        QVERIFY(names().contains("Ay"));
        QVERIFY(!m_library->rename(a, "   ").isEmpty());
        QVERIFY(!m_library->rename("nothing", "x").isEmpty());
        QVERIFY(!m_library->rename("../x", "x").isEmpty());
        write("bad", "{");
        QVERIFY(!m_library->rename("bad", "x").isEmpty());
    }
    void trashing()
    {
        const QString a = made("A");
        const QString b = made("B");
        draw(); // not saved yet
        const auto drawn = doc()->elements();
        QCOMPARE(m_library->trash(b), QString());
        QVERIFY(!QFileInfo::exists(path(b)));
        QCOMPARE(m_library->boardId(), a);
        const QString trashed = qEnvironmentVariable("XDG_DATA_HOME") + "/Trash/files/" + b + ".json";
        QVERIFY(QFile::copy(trashed, path(b))); // the latest version went there
        QCOMPARE(onDisk(b).board.elements, drawn);
        QVERIFY(QFile::remove(path(b)));

        const QString c = made("C");
        QCOMPARE(m_library->trash(a), QString()); // not the open one
        QCOMPARE(m_library->boardId(), c);
        QCOMPARE(names(), QStringList{"C"});
        QCOMPARE(m_library->trash(c), QString());
        QCOMPARE(m_library->rowCount(), 0);
        QVERIFY(doc()->isEmpty());
        QTest::qWait(700);
        QVERIFY(!QFileInfo::exists(path(c))); // and no late save brings it back
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
    }
    void trashingThatFailsSaysSo()
    {
        if (geteuid() == 0)
            QSKIP("root ignores permissions");
        const QString a = made("A"), b = made("B");
        QCOMPARE(m_library->trash(made("C")), QString()); // so that there is a trash
        const QString boards = m_dir->filePath("boards");
        QFile::setPermissions(boards, QFile::ReadOwner | QFile::ExeOwner);
        const QString other = m_library->trash(a), open = m_library->trash(b);
        QFile::setPermissions(boards, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QVERIFY(!other.isEmpty());
        QVERIFY(!open.isEmpty());
        QCOMPARE(m_library->boardId(), b);
        QCOMPARE(names(), (QStringList{"B", "A"}));
    }
    void duplicating()
    {
        const auto item = notesEditor();
        const QString a = made("Plan");
        typeInto(item.get(), "unsaved words");
        const Element drawn = draw(); // neither saved yet
        QCOMPARE(m_library->duplicate(a), QString());
        const QString b = m_library->boardId(); // the copy is open
        QVERIFY(b != a);
        QCOMPARE(m_library->name(), "Plan copy");
        const auto original = onDisk(a).board, copy = onDisk(b).board;
        QCOMPARE(original.name, "Plan");
        QCOMPARE(original.notes, "# Plan\nunsaved words");
        QCOMPARE(copy.notes, "# Plan copy\nunsaved words");
        QCOMPARE(copy.elements.size(), original.elements.size());
        QCOMPARE(copy.elements.last().pos, drawn.pos);
        QVERIFY(copy.elements.last().id != original.elements.last().id);
        QCOMPARE(m_library->duplicate(b), QString()); // a copy of a copy
        QCOMPARE(m_library->name(), "Plan copy 2");
        QCOMPARE(m_library->duplicate(a), QString()); // not the open one
        QCOMPARE(m_library->name(), "Plan copy 3");
        QCOMPARE(m_library->rowCount(), 4);
        m_library->notes()->setItem(nullptr);
    }
    void picturesOutliveTheirPages()
    {
        const QString a = made("Trip"); // also makes the boards folder
        const PictureStore pictures(m_library->pictureFolder());
        QImage image(30, 20, QImage::Format_RGB32);
        image.fill(Qt::red);
        Element e;
        e.type = Element::Picture;
        e.size = image.size();
        e.picture = pictures.add(image).name;
        const QString file = pictures.pathOf(e.picture);
        doc()->add({e});
        QCOMPARE(m_library->duplicate(a), QString());
        const QString b = m_library->boardId();
        QCOMPARE(onDisk(b).board.elements.last().picture, e.picture);
        // A conflict keeps a copy of the page.
        change(b, "Theirs");
        draw();
        QVERIFY(!m_library->flush());
        const int before = backups();
        m_library->useDisk();
        QCOMPARE(backups(), before + 1);
        // Thrown away, and taken back out of the trash.
        QCOMPARE(m_library->trash(a), QString());
        QCOMPARE(m_library->trash(b), QString());
        QVERIFY(QFileInfo::exists(file));
        QVERIFY(QFile::copy(qEnvironmentVariable("XDG_DATA_HOME") + "/Trash/files/" + b + ".json", path(b)));
        // Without its picture's file the page still opens, and is saved whole.
        QVERIFY(QFile::remove(file));
        QVERIFY(m_library->openBoard(b));
        draw();
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(b).board.elements.size(), 3);
        QCOMPARE(onDisk(b).board.elements[1].picture, e.picture);
    }
    void duplicatingWhatCannotBe()
    {
        write("bad", "{ not a page");
        write("gone", R"({"version":1,"name":"Gone","elements":[]})");
        const QString a = made("A");
        QVERIFY(QFile::remove(path("gone")));
        const auto refused = [&](const QString &id) {
            const auto before = QDir(m_dir->filePath("boards")).entryList(QDir::Files);
            const bool said = !m_library->duplicate(id).isEmpty();
            return said && m_library->boardId() == a && QDir(m_dir->filePath("boards")).entryList(QDir::Files) == before;
        };
        QVERIFY(refused("bad"));
        QVERIFY(refused("gone"));
        QVERIFY(refused("../x"));
        // Nor while the open page has a problem of its own.
        const QString b = made("B");
        QVERIFY(m_library->openBoard(a));
        change(a, "theirs");
        draw();
        QVERIFY(refused(b));
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        m_library->useDisk();
        if (geteuid() != 0) {
            const auto all = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
            QFile::setPermissions(m_dir->filePath("boards"), QFile::ReadOwner | QFile::ExeOwner);
            const bool ok = refused(b);
            QFile::setPermissions(m_dir->filePath("boards"), all);
            QVERIFY(ok);
        }
    }
    void duplicatingAnOlderPage()
    {
        // From before titles, with a heading of its own; the original is not touched.
        const QByteArray old = R"({"version":2,"name":"Shed","notes":"# To buy\nnails","elements":[]})";
        write("old", old);
        QVERIFY(m_library->openLast({}));
        QCOMPARE(m_library->duplicate("old"), QString());
        QCOMPARE(m_library->name(), "Shed copy");
        QCOMPARE(onDisk(m_library->boardId()).board.notes, "# Shed copy\n# To buy\nnails");
        QFile file(path("old"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), old);
    }

    static QStringList shown(const PageList &list)
    {
        QStringList all;
        for (int i = 0; i < list.rowCount(); ++i)
            all.append(list.index(i).data(PageList::NameRole).toString());
        return all;
    }
    void pinnedPagesComeFirst()
    {
        const QString a = made("A"), b = made("B"), c = made("C");
        PageList list;
        new QAbstractItemModelTester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest, &list);
        list.setLibrary(m_library.get());
        QCOMPARE(shown(list), (QStringList{"C", "B", "A"}));
        QSignalSpy resets(&list, &QAbstractItemModel::modelReset);
        QSignalSpy inserts(&list, &QAbstractItemModel::rowsInserted);
        QFile file(path(a));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray before = file.readAll();
        const QDateTime when = QFileInfo(path(a)).lastModified();
        list.setPinned({a, "not here now"});
        QCOMPARE(shown(list), (QStringList{"A", "C", "B"}));
        QCOMPARE(list.index(0).data(PageList::GroupRole).toString(), "pinned");
        QCOMPARE(list.index(1).data(PageList::GroupRole).toString(), "today");
        list.setPinned({a, b});
        QCOMPARE(shown(list), (QStringList{"A", "B", "C"}));
        list.setPinned({b}); // back down
        QCOMPARE(shown(list), (QStringList{"B", "C", "A"}));
        QCOMPARE(resets.count(), 0);
        QCOMPARE(inserts.count(), 3); // only the row it is about, each time
        file.seek(0);
        QCOMPARE(file.readAll(), before);
        QCOMPARE(QFileInfo(path(a)).lastModified(), when);
    }
    void theListFollowsQuietly()
    {
        const QString a = made("A"), b = made("B"), c = made("C");
        PageList list;
        new QAbstractItemModelTester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest, &list);
        list.setLibrary(m_library.get());
        QSignalSpy resets(&list, &QAbstractItemModel::modelReset);
        QVERIFY(m_library->openBoard(a));
        QSignalSpy changes(&list, &QAbstractItemModel::dataChanged);
        const auto item = notesEditor();
        item->setProperty("text", "# Apple"); // as typed
        QCOMPARE(shown(list), (QStringList{"C", "B", "Apple"}));
        QCOMPARE(changes.count(), 1); // only that row
        QTRY_COMPARE_WITH_TIMEOUT(m_library->state(), BoardLibrary::Saved, 3000);
        QCOMPARE(shown(list), (QStringList{"Apple", "C", "B"}));
        QVERIFY(!m_library->trash(c).size());
        QCOMPARE(shown(list), (QStringList{"Apple", "B"}));
        made("D");
        QCOMPARE(shown(list), (QStringList{"D", "Apple", "B"}));
        QCOMPARE(resets.count(), 0); // so the view stays where it was scrolled to
        QCOMPARE(list.rowOf(b), 2);
        QCOMPARE(list.rowOf(c), -1);
        m_library->notes()->setItem(nullptr);
        m_library.reset();
        QCOMPARE(list.rowCount(), 0);
    }
    void aPageWrittenOnAgainIsUnderToday()
    {
        const auto old = [&](const QString &id) {
            write(id, R"({"version":1,"name":")" + id.toUtf8() + R"(","elements":[]})");
            QFile f(path(id));
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.setFileTime(QDateTime::currentDateTime().addDays(-1), QFileDevice::FileModificationTime);
        };
        old("a");
        old("b");
        m_library->refresh();
        // The first already, so it does not move; the view must still hear of its new heading.
        const QString first = m_library->index(0).data(BoardLibrary::IdRole).toString();
        QVERIFY(m_library->openBoard(first));
        PageList list;
        new QAbstractItemModelTester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest, &list);
        list.setLibrary(m_library.get());
        QSignalSpy inserts(&list, &QAbstractItemModel::rowsInserted);
        draw();
        QVERIFY(m_library->flush());
        QCOMPARE(list.index(0).data(PageList::IdRole).toString(), first);
        QCOMPARE(list.index(0).data(PageList::GroupRole).toString(), "today");
        QCOMPARE(list.index(1).data(PageList::GroupRole).toString(), "yesterday");
        QCOMPARE(inserts.count(), 1);
    }
    void aNewPageIsListedAtOnce()
    {
        const QString a = made("A"), b = made("B");
        PageList list;
        new QAbstractItemModelTester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest, &list);
        list.setLibrary(m_library.get());
        list.setPinned({a});
        QSignalSpy resets(&list, &QAbstractItemModel::modelReset);
        const auto item = notesEditor();
        const auto fresh = [&] { return list.index(1).data(PageList::FreshRole).toBool(); };
        QVERIFY(m_library->newBoard());
        const QString id = m_library->boardId(), name = m_library->name();
        QCOMPARE(shown(list), (QStringList{"A", name, "B"}));
        QCOMPARE(list.index(1).data(PageList::GroupRole).toString(), "today");
        QVERIFY(fresh());
        // Another in its place, and nothing left of the first.
        QVERIFY(m_library->newBoard());
        QCOMPARE(shown(list), (QStringList{"A", name, "B"}));
        QVERIFY(list.rowOf(id) < 0);
        // It is there all the time while it gets its name, its first words and its file.
        QSignalSpy removals(&list, &QAbstractItemModel::rowsRemoved);
        item->setProperty("text", "# Plan\nwords");
        QCOMPARE(shown(list), (QStringList{"A", "Plan", "B"}));
        QTRY_COMPARE_WITH_TIMEOUT(m_library->state(), BoardLibrary::Saved, 3000);
        QCOMPARE(shown(list), (QStringList{"A", "Plan", "B"}));
        QVERIFY(!fresh());
        QCOMPARE(removals.count(), 0);
        // Left blank, it is gone, and so it never had a file.
        QVERIFY(m_library->newBoard());
        QCOMPARE(list.rowCount(), 4);
        QVERIFY(m_library->openBoard(b));
        QCOMPARE(shown(list), (QStringList{"A", "Plan", "B"}));
        QCOMPARE(QFileInfo(path(a)).dir().entryList({"*.json"}, QDir::Files).size(), 3);
        QCOMPARE(resets.count(), 0);
        m_library->notes()->setItem(nullptr);
    }
    void theListKeepsUpWithAnything()
    {
        for (int i = 0; i < 12; ++i)
            write(QString::number(i), QStringLiteral(R"({"version":1,"name":"n%1","elements":[]})").arg(i).toUtf8());
        PageList list;
        new QAbstractItemModelTester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest, &list);
        list.setLibrary(m_library.get());
        QRandomGenerator random(7);
        QStringList pins;
        for (int round = 0; round < 150; ++round) {
            for (int k = random.bounded(4); k >= 0; --k) {
                const QString id = QString::number(random.bounded(16));
                const int what = random.bounded(4);
                if (what == 0)
                    QFile::remove(path(id));
                else if (what == 1)
                    pins.contains(id) ? void(pins.removeAll(id)) : pins.append(id);
                else {
                    write(id, QStringLiteral(R"({"version":1,"name":"n%1","elements":[]})").arg(random.bounded(99)).toUtf8());
                    QFile f(path(id));
                    QVERIFY(f.open(QIODevice::ReadWrite));
                    f.setFileTime(QDateTime::currentDateTime().addSecs(-3600 * random.bounded(2000)), QFileDevice::FileModificationTime);
                }
            }
            m_library->refresh();
            list.setPinned(pins);
            QStringList wantedIds;
            for (const QString &id : std::as_const(pins))
                if (QFileInfo::exists(path(id)))
                    wantedIds.append(id);
            wantedIds.append(m_library->boardId()); // begun, and not in a file
            for (int i = 0; i < m_library->rowCount(); ++i) {
                const QString id = m_library->index(i).data(BoardLibrary::IdRole).toString();
                if (!pins.contains(id))
                    wantedIds.append(id);
            }
            QStringList got;
            for (int i = 0; i < list.rowCount(); ++i)
                got.append(list.index(i).data(PageList::IdRole).toString());
            QCOMPARE(got, wantedIds);
        }
    }
    // Against a plain list made from scratch each time, and in a view with headings, as in the sidebar.
    void theListMatchesAPlainOne()
    {
        PageList list;
        new QAbstractItemModelTester(&list, QAbstractItemModelTester::FailureReportingMode::QtTest, &list);
        QQmlComponent component(&m_engine);
        component.setData(R"(import QtQuick
            ListView {
                width: 100; height: 20000; cacheBuffer: 20000; reuseItems: true
                section.property: "group"
                section.delegate: Item { readonly property bool heading: true; readonly property string shown: "[" + section + "]"; height: 20 }
                delegate: Item { required property string boardId; required property string name; readonly property string shown: boardId + "=" + name; height: 30 }
            })", {});
        std::unique_ptr<QQuickItem> view(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY2(view, qPrintable(component.errorString()));
        list.setLibrary(m_library.get());
        view->setProperty("model", QVariant::fromValue(&list));
        const auto item = notesEditor();
        QRandomGenerator random(2);
        QStringList pins;
        const auto touch = [&](const QString &id) {
            write(id, QStringLiteral(R"({"version":2,"name":"%1","notes":"%2text","elements":[]})")
                          .arg(random.bounded(2) ? "Monday evening" : "n" + QString::number(random.bounded(99)),
                               random.bounded(2) ? "# Title " + QString::number(random.bounded(99)) + "\\n" : QString()).toUtf8());
            QFile f(path(id));
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.setFileTime(QDateTime::currentDateTime().addSecs(-3600 * (random.bounded(2) ? random.bounded(50) : random.bounded(3000))),
                          QFileDevice::FileModificationTime);
        };
        for (int round = 0; round < 300; ++round) {
            const int several = round % 40 == 39 ? 45 : 1 + random.bounded(4);
            for (int k = 0; k < several; ++k) {
                const QString id = QStringLiteral("p%1").arg(random.bounded(60));
                switch (random.bounded(8)) {
                case 0: QFile::remove(path(id)); break;
                case 1: pins.contains(id) ? void(pins.removeAll(id)) : pins.append(id); break;
                case 2: if (pins.size() > 1) pins.move(0, random.bounded(pins.size())); break;
                case 3: m_library->openBoard(id); break;
                case 4: typeInto(item.get(), "x"); break;
                case 5: item->setProperty("text", "# T" + QString::number(random.bounded(99))); break;
                case 6: if (QFileInfo::exists(path(id))) m_library->rename(id, "r" + QString::number(random.bounded(99))); break;
                default: touch(id);
                }
                if (random.bounded(3) == 0)
                    list.setPinned(pins);
            }
            if (m_library->state() == BoardLibrary::Conflict)
                m_library->keepMine();
            if (random.bounded(2))
                m_library->refresh();
            list.setPinned(pins);

            QStringList wanted, shown, inView;
            const auto add = [&](int i, const QString &group) {
                const QModelIndex at = m_library->index(i);
                wanted.append(at.data(BoardLibrary::IdRole).toString() + u'=' + at.data(BoardLibrary::NameRole).toString() + u'/' + group);
            };
            for (const QString &id : std::as_const(pins)) {
                for (int i = 0; i < m_library->rowCount(); ++i) {
                    if (m_library->index(i).data(BoardLibrary::IdRole).toString() == id)
                        add(i, "pinned");
                }
            }
            bool listed = false; // the open page; if it has no file yet, it is the first of today
            for (int i = 0; i < m_library->rowCount(); ++i)
                listed |= m_library->index(i).data(BoardLibrary::IdRole).toString() == m_library->boardId();
            if (!listed && m_library->editable())
                wanted.append(m_library->boardId() + u'=' + m_library->name() + QStringLiteral("/today"));
            for (int i = 0; i < m_library->rowCount(); ++i) {
                if (!pins.contains(m_library->index(i).data(BoardLibrary::IdRole).toString()))
                    add(i, m_library->index(i).data(BoardLibrary::GroupRole).toString());
            }
            for (int i = 0; i < list.rowCount(); ++i) {
                const QModelIndex at = list.index(i);
                shown.append(at.data(PageList::IdRole).toString() + u'=' + at.data(PageList::NameRole).toString() + u'/'
                             + at.data(PageList::GroupRole).toString());
            }
            QCOMPARE(shown, wanted);

            QMetaObject::invokeMethod(view.get(), "forceLayout");
            QMultiMap<qreal, QString> placed;
            const auto rows = view->property("contentItem").value<QQuickItem *>()->childItems();
            for (const QQuickItem *heading : rows) {
                if (heading->isVisible() && heading->property("heading").isValid())
                    placed.insert(heading->y(), heading->property("shown").toString());
            }
            for (int i = 0; i < list.rowCount(); ++i) {
                QQuickItem *row = nullptr;
                QMetaObject::invokeMethod(view.get(), "itemAtIndex", qReturnArg(row), i);
                QVERIFY(row);
                placed.insert(row->y() + 1, row->property("shown").toString());
            }
            QString group;
            for (const QString &row : std::as_const(placed)) {
                if (row.startsWith(u'['))
                    group = row.sliced(1).chopped(1);
                else
                    inView.append(row + u'/' + group);
            }
            QCOMPARE(inView, wanted);
        }
        m_library->notes()->setItem(nullptr);
    }
    void conflictStaysPut()
    {
        const QString other = made("Other");
        const QString id = made("Mine");
        change(id, "Theirs");
        draw();
        const auto drawn = doc()->elements();
        QVERIFY(!m_library->flush());
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        QVERIFY(!m_library->openBoard(other));
        QVERIFY(!m_library->newBoard());
        QVERIFY(!m_library->openLast(other));
        QVERIFY(!m_library->rename(id, "x").isEmpty());
        QVERIFY(!m_library->trash(id).isEmpty());
        QTemporaryDir elsewhere;
        QVERIFY(!m_library->setFolder(folderIn(elsewhere)));
        QCOMPARE(m_library->boardId(), id);
        QCOMPARE(doc()->elements(), drawn);
        QCOMPARE(onDisk(id).board.name, "Theirs");
        draw(); // still possible, and kept
        m_library->keepMine();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QCOMPARE(onDisk(id).board.elements, doc()->elements());
        QCOMPARE(onDisk(id).board.name, "Mine");
    }
    void useDiskKeepsACopyOfMine()
    {
        const QString id = made("Mine");
        change(id, "Theirs");
        draw();
        QVERIFY(!m_library->flush());
        const int before = backups();
        m_library->useDisk();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QCOMPARE(m_library->name(), "Theirs");
        QCOMPARE(doc()->elements().size(), 1);
        QCOMPARE(backups(), before + 1);
    }
    void damagedFileNeverReplacesMine()
    {
        const QString id = made("Mine");
        write(id, "{ broken");
        m_library->refresh();
        QCOMPARE(doc()->elements().size(), 1);
        draw();
        QVERIFY(!m_library->flush());
        m_library->useDisk();
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        QCOMPARE(doc()->elements().size(), 2);
        m_library->keepMine();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QCOMPARE(onDisk(id).board.elements.size(), 2);
    }
    void vanishedFileKeepsTheDrawing()
    {
        const QString id = made("Mine");
        QVERIFY(QFile::remove(path(id)));
        m_library->refresh();
        QCOMPARE(m_library->state(), BoardLibrary::Conflict);
        QCOMPARE(doc()->elements().size(), 1);
        QCOMPARE(m_library->rowCount(), 0);
        m_library->keepMine();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QCOMPARE(onDisk(id).board.elements.size(), 1);
        QCOMPARE(m_library->rowCount(), 1);
        // Or let it go.
        QVERIFY(QFile::remove(path(id)));
        m_library->refresh();
        m_library->useDisk();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QVERIFY(doc()->isEmpty());
        QVERIFY(backups() >= 1);
    }
    void refreshPicksUpOutsideChanges()
    {
        const QString id = made("Mine");
        QSignalSpy loads(doc(), &BoardDocument::loaded);
        m_library->refresh();
        QCOMPARE(loads.count(), 0); // nothing changed, so undo history stays
        QVERIFY(doc()->canUndo());
        change(id, "Theirs");
        m_library->refresh();
        QCOMPARE(m_library->name(), "Theirs");
        draw();
        QVERIFY(m_library->flush());
    }
    void unreadableBoardIsLeftAlone()
    {
        const QString good = made("Good");
        write("bad", "{\"version\":2,\"name\":\"n\",\"elements\":[]}");
        QVERIFY(m_library->openBoard("bad"));
        QCOMPARE(m_library->state(), BoardLibrary::Unreadable);
        QVERIFY(!m_library->editable());
        QVERIFY(!m_library->message().isEmpty());
        draw(); // the canvas should not allow it, but if it did
        QVERIFY(m_library->flush());
        QVERIFY(!m_library->rename("bad", "x").isEmpty());
        QVERIFY(m_library->openLast({}));
        QCOMPARE(m_library->boardId(), good); // skips the one that cannot be read
        QVERIFY(m_library->editable());
        QFile f(path("bad"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), "{\"version\":2,\"name\":\"n\",\"elements\":[]}");
    }
    void failedSaveKeepsTheDrawingAndRecovers()
    {
        const auto all = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
        QFile::setPermissions(m_dir->path(), QFile::ReadOwner | QFile::ExeOwner);
        draw();
        QTRY_COMPARE_WITH_TIMEOUT(m_library->state(), BoardLibrary::SaveFailed, 3000);
        QVERIFY(!m_library->newBoard());
        QCOMPARE(doc()->elements().size(), 1);
        doc()->undo(); // nothing left to save, so nothing is wrong any more
        QVERIFY(m_library->flush());
        doc()->redo();
        QVERIFY(!m_library->flush());
        QVERIFY(!m_library->rename(m_library->boardId(), "x").isEmpty());
        QFile::setPermissions(m_dir->path(), all);
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(m_library->boardId()).board.elements.size(), 1);
    }
    void switchingFolder()
    {
        const QString id = made("Here");
        draw();
        const auto drawn = doc()->elements();
        QTemporaryDir other;
        QVERIFY(m_library->setFolder(folderIn(other)));
        QCOMPARE(onDisk(id).board.elements, drawn);
        QVERIFY(doc()->isEmpty());
        QCOMPARE(m_library->rowCount(), 0);
        draw();
        QVERIFY(m_library->flush());
        QCOMPARE(onDisk(id).board.elements, drawn);
        QVERIFY(m_library->setFolder(folderIn(*m_dir)));
        QCOMPARE(m_library->boardId(), id);
        QCOMPARE(doc()->elements(), drawn);
    }
    void missingChosenFolder()
    {
        const DataFolder gone{m_dir->filePath("unplugged"), m_dir->filePath("unplugged/.backups"), true};
        QVERIFY(m_library->setFolder(gone));
        QCOMPARE(m_library->state(), BoardLibrary::Unreadable);
        QVERIFY(!m_library->message().isEmpty());
        QVERIFY(m_library->newBoard());
        m_library->refresh();
        QCOMPARE(m_library->state(), BoardLibrary::Unreadable);
        QVERIFY(!QFileInfo::exists(gone.entries));
        QDir().mkpath(gone.entries);
        m_library->refresh();
        QCOMPARE(m_library->state(), BoardLibrary::Saved);
        QVERIFY(m_library->editable());
        draw();
        QVERIFY(m_library->flush());
    }
    void closingSaves()
    {
        draw();
        const QString id = m_library->boardId();
        m_library.reset();
        QCOMPARE(onDisk(id).board.elements.size(), 1);
    }
    void closingDuringABackgroundSave()
    {
        for (int i = 0; i < 5; ++i) {
            m_library = std::make_unique<BoardLibrary>(folderIn(*m_dir), nullptr);
            draw();
            QTest::qWait(490 + i * 5);
            draw();
            const QString id = m_library->boardId();
            m_library.reset();
            QCOMPARE(onDisk(id).board.elements.size(), 2);
        }
    }
    void randomUseLosesNothing()
    {
        QRandomGenerator random(7);
        QHash<QString, QList<Element>> expected;
        for (int i = 0; i < 500; ++i) {
            const auto keys = expected.keys();
            switch (random.bounded(9)) {
            case 0: QVERIFY(m_library->newBoard()); break;
            case 1: if (!keys.isEmpty()) QVERIFY(m_library->openBoard(keys[random.bounded(keys.size())])); break;
            case 2: doc()->undo(); break;
            case 3: doc()->redo(); break;
            case 4: QVERIFY(m_library->flush()); break;
            case 5: QTest::qWait(random.bounded(20)); break;
            case 6: m_library->refresh(); break;
            case 7: if (!doc()->isEmpty()) doc()->remove({doc()->elements().first().id}); break;
            default: draw();
            }
            // Boards exist once they were saved with something on them.
            if (expected.contains(m_library->boardId()) || !doc()->isEmpty()) {
                QVERIFY(m_library->flush());
                expected[m_library->boardId()] = doc()->elements();
            }
        }
        QVERIFY(expected.size() > 3);
        QCOMPARE(m_library->rowCount(), expected.size());
        for (auto it = expected.cbegin(); it != expected.cend(); ++it)
            QCOMPARE(onDisk(it.key()).board.elements, it.value());
    }
};

QTEST_MAIN(TestBoardLibrary)
#include "test_boardlibrary.moc"
