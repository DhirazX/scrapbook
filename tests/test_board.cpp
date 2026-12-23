#include "board/boarddocument.h"
#include "board/boardstore.h"
#include "board/pagesearch.h"

#include <QElapsedTimer>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <limits>

using namespace scrapbook;

namespace {

Element make(Element::Type type, const QString &id = newElementId())
{
    Element e;
    e.id = id;
    e.type = type;
    e.pos = {10, 20};
    e.seed = 4294967295u;
    if (type == Element::Stroke)
        e.points = {{0, 0}, {50, 0}, {50, 40}};
    else
        e.size = {100, 60};
    if (type == Element::Text)
        e.text = QStringLiteral("नमस्ते \"x\"\n\\ 🙂");
    return e;
}

const QList<Element::Type> kTypes{Element::Stroke, Element::Rect, Element::Arrow, Element::Text};

}

class TestBoard : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    DataFolder folder() const { return {m_dir->filePath("boards"), m_dir->filePath(".backups/boards"), false}; }
    BoardStore store() const { return BoardStore(folder()); }
    QString path(const QString &id) const { return m_dir->filePath("boards/" + id + ".json"); }
    QByteArray onDisk(const QString &id) const
    {
        QFile f(path(id));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<none>");
    }
    void write(const QString &id, const QByteArray &data)
    {
        QDir().mkpath(m_dir->filePath("boards"));
        QFile f(path(id));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    static QByteArray boardWith(const QByteArray &element)
    {
        return "{\"version\":1,\"name\":\"n\",\"elements\":[" + element + "]}";
    }

private slots:
    void initTestCase()
    {
        // Keep the user's real trash out of this.
        static QTemporaryDir home;
        qputenv("XDG_DATA_HOME", home.path().toUtf8());
    }
    void init() { m_dir = std::make_unique<QTemporaryDir>(); }

    void elementsSurviveJson()
    {
        for (const auto type : kTypes) {
            Element e = make(type);
            e.color = Element::Purple;
            e.thickness = 2;
            e.filled = type == Element::Rect;
            const auto back = Element::fromJson(e.toJson());
            QVERIFY(back);
            QCOMPARE(*back, e);
        }
        Element odd = make(Element::Stroke);
        odd.pos = {1.0 / 3, -1e-9};
        odd.points = {{0.005, 1234567.891}};
        const auto once = Element::fromJson(odd.toJson());
        QVERIFY(once);
        QCOMPARE(once->toJson(), odd.toJson());
        QCOMPARE(once->pos.x(), 0.33);
    }

    void badElementsAreRefused_data()
    {
        QTest::addColumn<QByteArray>("json");
        const char *rows[] = {
            "{}", "{\"id\":\"a\"}", "{\"id\":\"a\",\"type\":\"rect\"}",
            "{\"id\":\"a\",\"type\":\"blob\",\"x\":0,\"y\":0}",
            "{\"id\":5,\"type\":\"rect\",\"x\":0,\"y\":0}",
            "{\"id\":\"\",\"type\":\"rect\",\"x\":0,\"y\":0}",
            "{\"id\":\"a\",\"type\":\"rect\",\"x\":\"0\",\"y\":0}",
            "{\"id\":\"a\",\"type\":\"rect\",\"x\":1e300,\"y\":0,\"w\":1,\"h\":1}",
            "{\"id\":\"a\",\"type\":\"rect\",\"x\":0,\"y\":0,\"w\":-5,\"h\":1}",
            "{\"id\":\"a\",\"type\":\"rect\",\"x\":0,\"y\":0,\"color\":\"beige\"}",
            "{\"id\":\"a\",\"type\":\"rect\",\"x\":0,\"y\":0,\"thickness\":7}",
            "{\"id\":\"a\",\"type\":\"rect\",\"x\":0,\"y\":0,\"seed\":-1}",
            "{\"id\":\"a\",\"type\":\"rect\",\"x\":0,\"y\":0,\"filled\":1}",
            "{\"id\":\"a\",\"type\":\"stroke\",\"x\":0,\"y\":0}",
            "{\"id\":\"a\",\"type\":\"stroke\",\"x\":0,\"y\":0,\"points\":[1,2,3]}",
            "{\"id\":\"a\",\"type\":\"stroke\",\"x\":0,\"y\":0,\"points\":[1,null]}",
            "{\"id\":\"a\",\"type\":\"text\",\"x\":0,\"y\":0,\"fontSize\":0,\"text\":\"t\"}",
            "{\"id\":\"a\",\"type\":\"text\",\"x\":0,\"y\":0}",
        };
        int i = 0;
        for (const char *row : rows)
            QTest::addRow("%d", i++) << QByteArray(row);
    }
    void badElementsAreRefused()
    {
        QFETCH(QByteArray, json);
        const QJsonDocument parsed = QJsonDocument::fromJson(json);
        QVERIFY(parsed.isObject());
        QVERIFY(!Element::fromJson(parsed.object()));
        // One bad element makes the whole file off limits, and leaves it alone.
        const QByteArray file = boardWith(json);
        write("b", file);
        const auto loaded = store().load("b");
        QCOMPARE(loaded.status, ReadResult::Error);
        QVERIFY(!loaded.error.isEmpty());
        QCOMPARE(onDisk("b"), file);
    }

    void hitTesting()
    {
        Element rect = make(Element::Rect); // 10,20 to 110,80
        QVERIFY(rect.hit({10, 50}, 1));
        QVERIFY(rect.hit({60, 78}, 1));
        QVERIFY(!rect.hit({60, 50}, 1));
        QVERIFY(!rect.hit({200, 50}, 1));
        QVERIFY(rect.hitBySegment({60, 50}, {300, 50}, 0));
        QVERIFY(!rect.hitBySegment({40, 50}, {60, 50}, 0));
        rect.filled = true;
        QVERIFY(rect.hit({60, 50}, 0));

        Element arrow = make(Element::Arrow);
        arrow.size = {-100, -100};
        QVERIFY(arrow.hit({-40, -30}, 0));
        QVERIFY(!arrow.hit({-40, 10}, 1));
        QCOMPARE(arrow.bounds(), QRectF(-90, -80, 100, 100));

        const Element stroke = make(Element::Stroke);
        QVERIFY(stroke.hit({35, 20}, 0));
        QVERIFY(!stroke.hit({20, 50}, 1));
        QVERIFY(stroke.hitBySegment({40, 0}, {40, 100}, 0)); // jumps right over it
        QCOMPARE(stroke.bounds(), QRectF(10, 20, 50, 40));
        Element dot = stroke;
        dot.points = {{0, 0}};
        QVERIFY(dot.hit({11, 20}, 0));
        QVERIFY(dot.hitBySegment({0, 20}, {30, 20}, 0));

        const Element text = make(Element::Text);
        QVERIFY(text.hit({60, 50}, 0));
        QVERIFY(text.hitBySegment({60, -100}, {60, 300}, 0));
        QVERIFY(!text.hit({200, 50}, 5));
        QVERIFY(!Element().hit({0, 0}, 5)); // no points at all
    }

    void mapping()
    {
        const QRectF from(10, 20, 100, 60);
        for (const auto type : kTypes) {
            const Element e = make(type);
            QCOMPARE(e.mapped(from, from), e);
            Element moved = e;
            moved.pos += QPointF(5, -7);
            QCOMPARE(e.mapped(from, from.translated(5, -7)), moved);
        }
        const QRectF flipped(QPointF(110, 80), QPointF(-90, 20)); // twice as wide, both ways round
        const Element rect = make(Element::Rect).mapped(from, flipped);
        QCOMPARE(rect.pos, QPointF(-90, 20));
        QCOMPARE(rect.size, QSizeF(200, 60));
        const Element arrow = make(Element::Arrow).mapped(from, flipped);
        QCOMPARE(arrow.pos, QPointF(110, 80));
        QCOMPARE(arrow.size, QSizeF(-200, -60));
        const Element text = make(Element::Text).mapped(from, QRectF(10, 20, 200, 180));
        QCOMPARE(text.fontSize, 56.0);
        QCOMPARE(text.size, QSizeF(200, 120));

        Element line = make(Element::Arrow);
        line.size = {100, 0};
        const Element wider = line.mapped(line.bounds(), QRectF(10, 50, 200, 0));
        QCOMPARE(wider.pos, QPointF(10, 50));
        QCOMPARE(wider.size, QSizeF(200, 0));
        // Nonsense in, the original out.
        const double inf = std::numeric_limits<double>::infinity();
        QCOMPARE(rect.mapped(from, QRectF(0, 0, inf, 1)), rect);
    }

    void documentKeepsOnlyWhatAFileCanHold()
    {
        BoardDocument doc;
        Element bad = make(Element::Rect);
        bad.pos.setX(std::numeric_limits<double>::quiet_NaN());
        Element far = make(Element::Rect);
        far.pos.setY(1e12);
        Element hollow = make(Element::Stroke);
        hollow.points.clear();
        doc.add({bad, far, hollow});
        QVERIFY(doc.isEmpty());
        QVERIFY(!doc.canUndo());

        const Element a = make(Element::Rect, "same");
        doc.add({a, a});
        doc.add({a});
        QCOMPARE(doc.elements().size(), 3);
        QSet<QString> ids;
        for (const Element &e : doc.elements())
            ids.insert(e.id);
        QCOMPARE(ids.size(), 3);

        Element fine = make(Element::Stroke, "fine");
        fine.points = {{1.0 / 3, 2.0 / 3}, {1e6 / 7, -5}};
        doc.load({fine});
        const auto back = Element::fromJson(doc.elements().first().toJson());
        QCOMPARE(*back, doc.elements().first());
        QVERIFY(back->points.first().x() == doc.elements().first().points.first().x()); // to the bit
        bad.id = "fine";
        doc.update({bad});
        QVERIFY(!doc.canUndo());
    }

    void changesThatChangeNothingAddNoStep()
    {
        BoardDocument doc;
        const Element a = make(Element::Rect, "a");
        doc.add({a});
        QSignalSpy spy(&doc, &BoardDocument::changed);
        doc.add({});
        doc.update({a});
        doc.update({make(Element::Rect, "stranger")});
        doc.remove({"stranger"});
        QCOMPARE(spy.count(), 0);
        doc.undo();
        QVERIFY(doc.isEmpty());
        QVERIFY(!doc.canUndo());
        QVERIFY(doc.canRedo());
        doc.undo();
        doc.redo();
        QCOMPARE(doc.elements(), QList<Element>{a});
        doc.load({a});
        QVERIFY(!doc.canUndo() && !doc.canRedo());
    }

    void randomEditsUndoExactly()
    {
        for (quint32 seed = 1; seed <= 12; ++seed) {
            QRandomGenerator random(seed);
            BoardDocument doc;
            QSet<QString> told;
            connect(&doc, &BoardDocument::changed, this, [&](const QSet<QString> &ids) { told = ids; });
            QList<QList<Element>> history{doc.elements()};
            qsizetype at = 0;
            const auto some = [&] {
                QSet<QString> ids;
                for (const Element &e : doc.elements()) {
                    if (random.bounded(4) == 0)
                        ids.insert(e.id);
                }
                return ids;
            };
            for (int i = 0; i < 900; ++i) {
                const QList<Element> before = doc.elements();
                const int what = random.bounded(10);
                if (what < 3) {
                    QList<Element> more;
                    for (int n = random.bounded(4); n >= 0; --n)
                        more.append(make(kTypes[random.bounded(4)]));
                    doc.add(more);
                } else if (what < 4) {
                    doc.remove(some());
                } else if (what < 6) {
                    QList<Element> altered;
                    for (const QString &id : some()) {
                        Element e = *doc.find(id);
                        e.pos += QPointF(random.bounded(100) / 7.0, 0);
                        altered.append(e);
                    }
                    doc.update(altered);
                } else if (what < 8) {
                    QCOMPARE(doc.canUndo(), at > 0);
                    doc.undo();
                    at = qMax<qsizetype>(0, at - 1);
                    QCOMPARE(doc.elements(), history[at]);
                    continue;
                } else {
                    QCOMPARE(doc.canRedo(), at + 1 < history.size());
                    doc.redo();
                    at = qMin(history.size() - 1, at + 1);
                    QCOMPARE(doc.elements(), history[at]);
                    continue;
                }
                if (doc.elements() == before)
                    continue;
                history.resize(at + 1);
                history.append(doc.elements());
                ++at;
                // Exactly the elements that differ were announced.
                QSet<QString> differ;
                for (const Element &e : before) {
                    const Element *now = doc.find(e.id);
                    if (!now || *now != e)
                        differ.insert(e.id);
                }
                for (const Element &e : doc.elements()) {
                    if (std::ranges::find(before, e.id, &Element::id) == before.end())
                        differ.insert(e.id);
                }
                QCOMPARE(told, differ);
            }
            while (doc.canUndo())
                doc.undo();
            QCOMPARE(doc.elements(), history.first());
            while (doc.canRedo())
                doc.redo();
            QCOMPARE(doc.elements(), history.last());
        }
    }

    void largeBoardsStayQuick()
    {
        QList<Element> many;
        QSet<QString> ids;
        for (int i = 0; i < 5000; ++i) {
            many.append(make(Element::Stroke));
            ids.insert(many.last().id);
        }
        BoardDocument doc;
        QElapsedTimer clock;
        clock.start();
        doc.add(many);
        doc.remove(ids);
        doc.undo();
        QCOMPARE(doc.elements().size(), 5000);
        qInfo("add, remove and undo 5,000 elements: %lld ms", clock.elapsed());
        QVERIFY(clock.elapsed() < 5000);
    }

    void saveAndLoad()
    {
        Board board{"b", "Ideas \"quoted\"\nनेपाली", {}};
        for (const auto type : kTypes)
            board.elements.append(make(type));
        BoardStore s = store();
        const auto saved = s.save(board, {});
        QCOMPARE(saved.status, WriteResult::Saved);
        const auto loaded = s.load("b");
        QCOMPARE(loaded.status, ReadResult::Ok);
        QCOMPARE(loaded.board.name, board.name);
        QCOMPARE(loaded.board.elements, board.elements);
        QCOMPARE(loaded.fingerprint, saved.fingerprint);
        QCOMPARE(s.save(loaded.board, loaded.fingerprint).status, WriteResult::Unchanged);

        const QByteArray file = onDisk("b");
        QVERIFY(file.startsWith("{\n  \"version\": 1,\n  \"name\": "));
        QCOMPARE(file.count('\n'), 4 + 1 + 4 + 1); // head, a line per element, end
        for (const Element &e : board.elements)
            QCOMPARE(file.count(e.id.toUtf8()), 1);
    }

    void notesAreKeptWithTheDrawing()
    {
        BoardStore s = store();
        const QString notes = QStringLiteral("# Idea\n\n- \"quoted\" \\ back\n\"elements\": [\nनेपाली 🙂\ttab");
        const Board board{"b", "n", {make(Element::Rect)}, notes};
        QCOMPARE(s.save(board, {}).status, WriteResult::Saved);
        const auto loaded = s.load("b");
        QCOMPARE(loaded.status, ReadResult::Ok);
        QCOMPARE(loaded.board.notes, notes);
        QCOMPARE(loaded.board.elements, board.elements);
        QVERIFY(onDisk("b").startsWith("{\n  \"version\": 2,\n"));
        QCOMPARE(s.list().first().beginning, QStringLiteral("Idea"));
        QCOMPARE(s.save(loaded.board, loaded.fingerprint).status, WriteResult::Unchanged);
        // Notes alone are worth a file; blank ones are not.
        QCOMPARE(s.save({"only", "n", {}, "words"}, {}).status, WriteResult::Saved);
        QCOMPARE(s.save({"blank", "n", {}, " \n"}, {}).status, WriteResult::Unchanged);
    }
    void wipedNotesLeaveACopyHoweverLargeTheDrawing()
    {
        BoardStore s = store();
        Board board{"b", "n", {}, "start"};
        for (int i = 0; i < 300; ++i)
            board.elements.append(make(Element::Rect));
        QByteArray print = s.save(board, {}).fingerprint;
        board.notes += " more";
        print = s.save(board, print).fingerprint; // uses up the day's ordinary backup
        board.notes = QString("many good thoughts ").repeated(20);
        const QString precious = board.notes;
        print = s.save(board, print).fingerprint;
        board.notes = "x";
        QCOMPARE(s.save(board, print).status, WriteResult::Saved);
        const QDir backups(m_dir->filePath(".backups/boards"));
        bool kept = false;
        for (const QString &name : backups.entryList(QDir::Files)) {
            QFile f(backups.filePath(name));
            QVERIFY(f.open(QIODevice::ReadOnly));
            kept |= f.readAll().contains(precious.toUtf8());
        }
        QVERIFY(kept);
        QVERIFY(backups.entryList(QDir::Files).size() <= 3);
    }
    void aWipedDrawingLeavesACopyHoweverLongTheNotes()
    {
        BoardStore s = store();
        Board board{"b", "n", {}, QString("long notes ").repeated(600)};
        QByteArray print = s.save(board, {}).fingerprint;
        board.notes += "x";
        print = s.save(board, print).fingerprint; // uses up the day's ordinary backup
        for (int i = 0; i < 8; ++i)
            board.elements.append(make(Element::Rect));
        print = s.save(board, print).fingerprint;
        const QByteArray precious = onDisk("b");
        board.elements.clear();
        QCOMPARE(s.save(board, print).status, WriteResult::Saved);
        const QDir backups(m_dir->filePath(".backups/boards"));
        bool kept = false;
        for (const QString &name : backups.entryList(QDir::Files)) {
            QFile f(backups.filePath(name));
            QVERIFY(f.open(QIODevice::ReadOnly));
            kept |= f.readAll() == precious;
        }
        QVERIFY(kept);
    }
    void beginnings_data()
    {
        QTest::addColumn<QString>("notes");
        QTest::addColumn<QString>("beginning");
        QTest::newRow("heading") << "\n\n## Big **plan**\nmore" << "Big plan";
        QTest::newRow("task") << "- [ ] buy *tea*" << "buy *tea*";
        QTest::newRow("rule first") << "---\n1. one" << "one";
        QTest::newRow("nothing") << "***\n \n" << "";
    }
    void beginnings()
    {
        QFETCH(QString, notes);
        BoardStore s = store();
        s.save({"b", "n", {make(Element::Rect)}, notes}, {});
        QTEST(s.list().first().beginning, "beginning");
    }
    void searchCoversNamesNotesAndDrawnText()
    {
        BoardStore s = store();
        Element label = make(Element::Text);
        label.text = "Launch rocket";
        s.save({"a", "Trip", {label}, "Pack the tent\nand tea"}, {});
        s.save({"b", "Budget", {make(Element::Rect)}, "tea money"}, {});
        const auto find = [&](const QString &q) { return searchPages(m_dir->filePath("boards"), q); };
        QCOMPARE(find("TEA").size(), 2);
        QCOMPARE(find("tent trip rocket").size(), 1); // spread over all three
        const auto tent = find("tent");
        QCOMPARE(tent.size(), 1);
        QCOMPARE(tent[0].match.position, 9);
        QCOMPARE(tent[0].match.snippet, QStringLiteral("Pack the tent"));
        QCOMPARE(find("rocket")[0].match.position, -1);
        QCOMPARE(find("rocket")[0].match.snippet, QStringLiteral("Launch rocket"));
        QCOMPARE(find("budget")[0].match.matchLength, 0);
        QVERIFY(find("nothing like it").isEmpty());
        QVERIFY(find(" ").isEmpty());
        // Changed files are read again.
        auto b = s.load("b");
        b.board.notes = "coffee money, much more of it";
        s.save(b.board, b.fingerprint);
        QCOMPARE(find("tea").size(), 1);
        QCOMPARE(find("coffee").size(), 1);
    }

    void emptyBoards()
    {
        BoardStore s = store();
        QCOMPARE(s.save({"b", "n", {}}, {}).status, WriteResult::Unchanged);
        QVERIFY(!QDir(m_dir->filePath("boards")).exists());
        const auto first = s.save({"b", "n", {make(Element::Rect)}}, {});
        const auto emptied = s.save({"b", "n", {}}, first.fingerprint);
        QCOMPARE(emptied.status, WriteResult::Saved);
        QVERIFY(s.load("b").board.elements.isEmpty());
        QCOMPARE(s.load("b").status, ReadResult::Ok);
        QCOMPARE(s.list().size(), 1);
    }

    void filesWeWouldImpoverishAreRefused_data()
    {
        QTest::addColumn<QByteArray>("file");
        const QByteArray good = QJsonDocument(make(Element::Rect).toJson()).toJson(QJsonDocument::Compact);
        QByteArray extra = good;
        extra.insert(1, "\"rotation\":3,");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("garbage") << QByteArray("\xff\x00\x01", 3);
        QTest::newRow("cut off") << boardWith(good).chopped(5);
        QTest::newRow("array") << QByteArray("[]");
        QTest::newRow("newer") << QByteArray("{\"version\":3,\"name\":\"n\",\"notes\":\"\",\"elements\":[]}");
        QTest::newRow("notes missing") << QByteArray("{\"version\":2,\"name\":\"n\",\"elements\":[]}");
        QTest::newRow("notes damaged") << QByteArray("{\"version\":2,\"name\":\"n\",\"notes\":5,\"elements\":[]}");
        QTest::newRow("notes in an old file") << QByteArray("{\"version\":1,\"name\":\"n\",\"notes\":\"x\",\"elements\":[]}");
        QTest::newRow("no version") << QByteArray("{\"name\":\"n\",\"elements\":[]}");
        QTest::newRow("no elements") << QByteArray("{\"version\":1,\"name\":\"n\"}");
        QTest::newRow("unknown top field") << QByteArray("{\"version\":1,\"name\":\"n\",\"elements\":[],\"grid\":1}");
        QTest::newRow("unknown field") << boardWith(extra);
        QTest::newRow("not an object") << boardWith("7");
    }
    void filesWeWouldImpoverishAreRefused()
    {
        QFETCH(QByteArray, file);
        write("b", file);
        const auto loaded = store().load("b");
        QCOMPARE(loaded.status, ReadResult::Error);
        QVERIFY(!loaded.error.isEmpty());
        const auto list = store().list();
        QCOMPARE(list.size(), 1);
        QVERIFY(!list.first().readable);
        QCOMPARE(list.first().name, "b");
        QCOMPARE(onDisk("b"), file);
    }

    void repeatedIdsAreToldApart()
    {
        const QByteArray one = QJsonDocument(make(Element::Rect, "same").toJson()).toJson(QJsonDocument::Compact);
        write("b", boardWith(one + "," + one));
        const auto loaded = store().load("b");
        QCOMPARE(loaded.status, ReadResult::Ok);
        QCOMPARE(loaded.board.elements.size(), 2);
        QVERIFY(loaded.board.elements[0].id != loaded.board.elements[1].id);
    }

    void idsCannotLeaveTheFolder()
    {
        QDir().mkpath(m_dir->filePath("boards"));
        QFile outside(m_dir->filePath("outside.json"));
        QVERIFY(outside.open(QIODevice::WriteOnly));
        outside.write(boardWith({}));
        outside.close();
        BoardStore s = store();
        for (const QString &id : {QString(), QStringLiteral("../outside"), QStringLiteral(".."), QStringLiteral(".hidden"),
                                  QStringLiteral("/etc/passwd"), QStringLiteral("a/b"), QStringLiteral("a\\b"),
                                  QString(QChar(0)), QString(300, u'x')}) {
            QCOMPARE(s.load(id).status, ReadResult::Error);
            QCOMPARE(s.save({id, "n", {make(Element::Rect)}}, {}, OnConflict::Overwrite).status, WriteResult::Error);
            QVERIFY(!s.trash(id).isEmpty());
            QVERIFY(!s.keepCopy({id, "n", {make(Element::Rect)}}).isEmpty());
        }
        QVERIFY(outside.exists());
        QCOMPARE(QDir(m_dir->path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                 (QStringList{"boards", "outside.json"}));
    }

    void conflictsAndBackups()
    {
        BoardStore s = store();
        const Board mine{"b", "mine", {make(Element::Rect)}};
        const auto first = s.save(mine, {});
        Board theirs = mine;
        theirs.name = "theirs";
        QCOMPARE(s.save(theirs, first.fingerprint).status, WriteResult::Saved);
        QCOMPARE(s.save(mine, first.fingerprint).status, WriteResult::Conflict);
        QCOMPARE(s.load("b").board.name, "theirs");
        QCOMPARE(s.save(mine, first.fingerprint, OnConflict::Overwrite).status, WriteResult::Saved);
        QCOMPARE(QDir(folder().backups).entryList({"b.json.*.bak"}, QDir::Files).size(), 2);
        QCOMPARE(s.keepCopy(mine), QString());
        QCOMPARE(QDir(folder().backups).entryList({"b.json.*.bak"}, QDir::Files).size(), 3);
    }

    void missingChosenFolder()
    {
        BoardStore s({m_dir->filePath("gone"), m_dir->filePath("gone/.backups"), true});
        QCOMPARE(s.load("b").status, ReadResult::Error);
        QCOMPARE(s.save({"b", "n", {make(Element::Rect)}}, {}).status, WriteResult::Error);
        QVERIFY(s.list().isEmpty());
        QVERIFY(!s.trash("b").isEmpty());
        QVERIFY(!QFileInfo::exists(m_dir->filePath("gone")));
    }

    void listing()
    {
        BoardStore s = store();
        const QDateTime now = QDateTime::currentDateTime();
        const auto stamp = [&](const QString &id, int age) {
            QFile f(path(id));
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(now.addSecs(-age), QFileDevice::FileModificationTime));
        };
        const QString longName = QString(3000, QChar(0x928));
        s.save({"old", "Old, \"elements\": [", {make(Element::Rect)}}, {});
        s.save({"new", "New", {make(Element::Rect)}}, {});
        s.save({"long", longName, {make(Element::Rect)}}, {}); // too long to peek at
        write("hand", boardWith({}));                          // laid out by someone else
        write("cut", onDisk("new").chopped(6));
        write("notes.txt", "x");
        stamp("old", 500);
        stamp("new", 100);
        stamp("long", 200);
        stamp("hand", 300);
        stamp("cut", 400);
        QDir().mkpath(m_dir->filePath("boards/dir.json"));
        QFile::rename(path("notes.txt"), m_dir->filePath("boards/notes.txt"));
        for (int round = 0; round < 2; ++round) { // the second time from memory
            const auto list = s.list();
            QCOMPARE(list.size(), 5);
            QCOMPARE(list[0].id, "new");
            QCOMPARE(list[0].name, "New");
            QCOMPARE(list[1].name, longName);
            QCOMPARE(list[2].name, "n");
            QCOMPARE(list[3].id, "cut");
            QVERIFY(!list[3].readable);
            QCOMPARE(list[4].name, "Old, \"elements\": [");
            QVERIFY(list[4].readable);
        }
        Board renamed = s.load("old").board;
        renamed.name = "Renamed";
        s.save(renamed, s.load("old").fingerprint);
        QCOMPARE(s.list().first().name, "Renamed");
    }

    void trashKeepsTheFile()
    {
        BoardStore s = store();
        s.save({"b", "n", {make(Element::Rect)}}, {});
        const QByteArray data = onDisk("b");
        QCOMPARE(s.trash("b"), QString());
        QVERIFY(!QFileInfo::exists(path("b")));
        QFile kept(qEnvironmentVariable("XDG_DATA_HOME") + "/Trash/files/b.json");
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), data);
        QCOMPARE(s.trash("b"), QString()); // already gone
    }

    void newIdsAreUsableAndDistinct()
    {
        QSet<QString> ids;
        for (int i = 0; i < 20; ++i)
            ids.insert(BoardStore::newId());
        QVERIFY(ids.size() >= 19);
        QCOMPARE(store().load(*ids.begin()).status, ReadResult::Missing);
    }
};

QTEST_GUILESS_MAIN(TestBoard)
#include "test_board.moc"
