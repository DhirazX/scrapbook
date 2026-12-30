#include "onsystem.h"

#include "files/filecontroller.h"

#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

using namespace scrapbook;

class TestFiles : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<QQuickItem> m_editor;
    std::unique_ptr<FileController> m_file;
    QQmlEngine m_engine;

    QString path(const QString &name) const { return m_dir->filePath("docs/" + name); }
    QByteArray onDisk(const QString &name) const
    {
        QFile f(path(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<none>");
    }
    void write(const QString &name, const QByteArray &data)
    {
        QFile f(path(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    void type(const char *text)
    {
        for (; *text; ++text)
            QTest::keyClick(m_window.get(), *text);
    }
    qsizetype backups() const
    {
        qsizetype n = 0;
        const QDir root(m_dir->filePath("backups"));
        for (const QString &sub : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            n += QDir(root.filePath(sub)).entryList({"*.bak"}, QDir::Files).size();
        return n;
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QDir().mkpath(m_dir->filePath("docs"));
        m_window = std::make_unique<QQuickWindow>();
        QQmlComponent component(&m_engine);
        component.setData("import QtQuick\nTextEdit { width: 400; height: 300; textFormat: TextEdit.PlainText }", {});
        m_editor.reset(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY(m_editor);
        m_editor->setParentItem(m_window->contentItem());
        m_window->show();
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        m_editor->forceActiveFocus();
        m_file = std::make_unique<FileController>(m_dir->filePath("backups"), nullptr);
        m_file->setEditor(m_editor.get());
    }
    void cleanup()
    {
        m_file.reset();
        m_editor.reset();
        m_window.reset();
    }

    void keepsHowItWasWritten_data()
    {
        QTest::addColumn<QByteArray>("before");
        QTest::addColumn<QByteArray>("after");
        QTest::newRow("no last line end") << QByteArray("one\ntwo") << QByteArray("xone\ntwo");
        QTest::newRow("last line end") << QByteArray("one\n") << QByteArray("xone\n");
        QTest::newRow("windows") << QByteArray("one\r\ntwo\r\n") << QByteArray("xone\r\ntwo\r\n");
        QTest::newRow("mark") << QByteArray("\xEF\xBB\xBFone\n") << QByteArray("\xEF\xBB\xBFxone\n");
        QTest::newRow("tabs and spaces") << QByteArray("\tone  \n\n\n  two\xC2\xA0three") << QByteArray("x\tone  \n\n\n  two\xC2\xA0three");
        QTest::newRow("nepali") << QByteArray("नेपाल 🎉\n") << QByteArray("xनेपाल 🎉\n");
        QTest::newRow("empty") << QByteArray() << QByteArray("x");
    }
    void keepsHowItWasWritten()
    {
        QFETCH(QByteArray, before);
        QFETCH(QByteArray, after);
        for (const char *name : {"a.txt", "a.md"}) {
            write(name, before);
            QVERIFY(m_file->open(path(name)));
            QVERIFY(m_file->flush());
            QCOMPARE(onDisk(name), before); // looking changes nothing
            type("x");
            QCOMPARE(m_file->state(), FileController::Unsaved);
            QVERIFY(m_file->flush());
            QCOMPARE(onDisk(name), after);
        }
        QCOMPARE(QDir(path("")).entryList(QDir::Files | QDir::Hidden), QStringList({"a.md", "a.txt"})); // nothing left beside them
        QCOMPARE(backups(), before.isEmpty() ? 0 : 2);
    }
    // Signs coming and going is only a matter of looks: no edit, and nothing to undo.
    void hidingSignsIsNoEdit()
    {
        const QByteArray text = "# T\n**a** [b](http://c.d)\n> q";
        write("a.md", text);
        m_file->open(path("a.md"));
        for (int i = 0; i < 30; ++i)
            QTest::keyClick(m_window.get(), Qt::Key_Right);
        QTest::keyClick(m_window.get(), Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(m_file->state(), FileController::Saved);
        QVERIFY(!m_editor->property("canUndo").toBool());
        QTest::keyClick(m_window.get(), Qt::Key_End, Qt::ControlModifier);
        type("**x** ");
        for (int i = 0; i < 9 && m_editor->property("canUndo").toBool(); ++i)
            QTest::keyClick(m_window.get(), Qt::Key_Z, Qt::ControlModifier);
        QVERIFY(m_file->flush());
        QCOMPARE(onDisk("a.md"), text);
    }
    void savesByItself()
    {
        write("a.txt", "one");
        m_file->open(path("a.txt"));
        type("x");
        QTRY_COMPARE(onDisk("a.txt"), "xone");
        QTRY_COMPARE(m_file->state(), FileController::Saved);
    }
    void listsOnlyInMarkdown()
    {
        write("a.md", "- one");
        write("a.txt", "- one");
        for (const QString name : {"a.md", "a.txt"}) {
            m_file->open(path(name));
            QTest::keyClick(m_window.get(), Qt::Key_End);
            QTest::keyClick(m_window.get(), Qt::Key_Return);
            type("b");
            m_file->flush();
        }
        QCOMPARE(onDisk("a.md"), "- one\n- b");
        QCOMPARE(onDisk("a.txt"), "- one\nb");
    }
    void refusesWhatIsNotText()
    {
        write("latin.txt", "caf\xE9");
        write("zero.txt", QByteArray("a\0b", 3));
        write("long.txt", QByteArray(kLargestTextFile + 1, 'a'));
        for (const QString name : {"latin.txt", "zero.txt", "long.txt", "gone.txt"}) {
            const QByteArray before = onDisk(name);
            QVERIFY(m_file->open(path(name)));
            QCOMPARE(m_file->state(), FileController::Unreadable);
            QVERIFY(!m_file->message().isEmpty());
            type("x");
            QVERIFY(m_file->flush());
            QCOMPARE(onDisk(name), before);
        }
        QVERIFY(m_file->open(m_dir->path())); // a folder
        QCOMPARE(m_file->state(), FileController::Unreadable);
    }
    void lockedIsOnlyRead()
    {
        write("a.txt", "one");
        QFile::setPermissions(path("a.txt"), QFile::ReadOwner);
        m_file->open(path("a.txt"));
        QCOMPARE(m_file->state(), FileController::Locked);
        type("x");
        QVERIFY(m_file->flush());
        QCOMPARE(onDisk("a.txt"), "one");
        QFile::setPermissions(path("a.txt"), QFile::ReadOwner | QFile::WriteOwner);
        m_file->refresh();
        QCOMPARE(m_file->state(), FileController::Saved);
        type("x");
        QVERIFY(m_file->flush());
        QCOMPARE(onDisk("a.txt"), "xone");
    }
    void changedElsewhere()
    {
        write("a.txt", "one");
        m_file->open(path("a.txt"));
        write("a.txt", "two");
        m_file->refresh();
        QCOMPARE(m_editor->property("text").toString(), "two"); // nothing of ours to lose

        type("x");
        write("a.txt", "three");
        QVERIFY(!m_file->flush());
        QCOMPARE(m_file->state(), FileController::Conflict);
        QCOMPARE(onDisk("a.txt"), "three");
        QVERIFY(!m_file->close());
        QVERIFY(!m_file->open(path("b.txt"))); // stays
        QCOMPARE(m_file->name(), "a.txt");
        m_file->keepMine();
        QCOMPARE(onDisk("a.txt"), m_editor->property("text").toString().toUtf8());
        QVERIFY(onDisk("a.txt").contains('x'));

        type("y");
        write("a.txt", "four");
        QVERIFY(!m_file->flush());
        const qsizetype before = backups();
        m_file->useDisk();
        QCOMPARE(m_editor->property("text").toString(), "four");
        QCOMPARE(backups(), before + 1); // mine
    }
    void goneWhileOpen()
    {
        write("a.txt", "one");
        m_file->open(path("a.txt"));
        QFile::remove(path("a.txt"));
        m_file->refresh();
        QCOMPARE(m_file->state(), FileController::Conflict);
        QCOMPARE(m_editor->property("text").toString(), "one");
        m_file->keepMine();
        QCOMPARE(onDisk("a.txt"), "one");
    }
    void linkStaysALink()
    {
        NEEDS_LINKS(m_dir->path());
        write("real.txt", "one");
        QVERIFY(onsystem::makeLink(path("real.txt"), path("link.txt")));
        m_file->open(path("link.txt"));
        type("x");
        QVERIFY(m_file->flush());
        QVERIFY(QFileInfo(path("link.txt")).isSymLink());
        QCOMPARE(onDisk("real.txt"), "xone");
    }
    void permissionsStay()
    {
        write("a.sh", "one");
        const auto mode = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ReadOther;
        QFile::setPermissions(path("a.sh"), mode);
        const auto before = QFile::permissions(path("a.sh"));
        m_file->open(path("a.sh"));
        type("x");
        QVERIFY(m_file->flush());
        QCOMPARE(QFile::permissions(path("a.sh")), before);
    }
    void closingLetsGo()
    {
        write("a.txt", "one");
        m_file->open(path("a.txt"));
        type("x");
        QVERIFY(m_file->close());
        QCOMPARE(onDisk("a.txt"), "xone");
        QVERIFY(m_file->path().isEmpty());
        QVERIFY(m_file->flush());
        QCOMPARE(onDisk("a.txt"), "xone");
    }
};

QTEST_MAIN(TestFiles)
#include "test_files.moc"
