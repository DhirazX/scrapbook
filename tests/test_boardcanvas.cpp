#include "board/boardcanvas.h"
#include "board/shapes.h"

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickView>
#include <QSGRendererInterface>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>

#include <cmath>

using namespace scrapbook;

namespace {

Element box(double x, double y, double w = 100, double h = 80, bool filled = false)
{
    Element e;
    e.id = newElementId();
    e.type = Element::Rect;
    e.pos = {x, y};
    e.size = {w, h};
    e.filled = filled;
    e.seed = 7;
    return e;
}

Element note(double x, double y, const QString &text)
{
    Element e;
    e.id = newElementId();
    e.type = Element::Text;
    e.pos = {x, y};
    e.size = {120, 36};
    e.text = text;
    return e;
}

}

class TestBoardCanvas : public QObject
{
    Q_OBJECT

    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<BoardDocument> m_doc;
    std::unique_ptr<BoardCanvas> m_canvas;
    int m_steps = 0;

    const QList<Element> &all() const { return m_doc->elements(); }
    // How many undo steps were made since the last call.
    int steps()
    {
        int n = 0;
        while (m_doc->canUndo()) {
            m_doc->undo();
            ++n;
        }
        for (int i = 0; i < n; ++i)
            m_doc->redo();
        return n - std::exchange(m_steps, n);
    }
    void press(QPointF p, Qt::KeyboardModifiers mods = {}, Qt::MouseButton b = Qt::LeftButton)
    {
        QTest::mousePress(m_window.get(), b, mods, p.toPoint());
    }
    void move(QPointF p, Qt::KeyboardModifiers mods = {}, Qt::MouseButton held = Qt::LeftButton)
    {
        QMouseEvent e(QEvent::MouseMove, p, m_window->mapToGlobal(p), Qt::NoButton, held, mods);
        QCoreApplication::sendEvent(m_window.get(), &e);
    }
    void release(QPointF p, Qt::KeyboardModifiers mods = {}, Qt::MouseButton b = Qt::LeftButton)
    {
        QTest::mouseRelease(m_window.get(), b, mods, p.toPoint());
        QTest::qWait(1);
    }
    void drag(QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}, Qt::MouseButton button = Qt::LeftButton)
    {
        press(a, mods, button);
        for (int i = 1; i <= 8; ++i)
            move(a + (b - a) * i / 8, mods, button);
        release(b, mods, button);
    }
    void click(QPointF p, Qt::KeyboardModifiers mods = {}) { press(p, mods); release(p, mods); }
    void doubleClick(QPointF p) { QTest::mouseDClick(m_window.get(), Qt::LeftButton, {}, p.toPoint()); }
    void key(Qt::Key k, Qt::KeyboardModifiers mods = {}) { QTest::keyClick(m_window.get(), k, mods); }
    void wheel(QPointF p, QPoint pixels, QPoint angle, Qt::KeyboardModifiers mods, Qt::ScrollPhase phase)
    {
        QWheelEvent e(p, m_window->mapToGlobal(p), pixels, angle, Qt::NoButton, mods, phase, false);
        QCoreApplication::sendEvent(m_window.get(), &e);
    }
    void put(const QList<Element> &elements)
    {
        m_doc->load(elements);
        m_steps = 0;
        m_canvas->setTool(BoardCanvas::Select);
    }
    QPointF at(double x, double y) const { return m_canvas->toItem({x, y}); }

    std::unique_ptr<QTemporaryDir> m_folder; // with pictures to add, and the board's own in it
    QString picture(const QString &name, int w, int h)
    {
        if (!m_folder) {
            m_folder = std::make_unique<QTemporaryDir>();
            QDir(m_folder->path()).mkpath(QStringLiteral("boards"));
        }
        m_canvas->setProperty("pictureFolder", m_folder->filePath(QStringLiteral("boards/pictures")));
        m_canvas->setProperty("page", QStringLiteral("one"));
        QImage image(w, h, QImage::Format_RGB32);
        image.fill(QColor(w % 256, h % 256, 90));
        const QString path = m_folder->filePath(name);
        image.save(path);
        return path;
    }
    void drop(const QStringList &paths, QPointF p, Qt::DropAction wanted = Qt::MoveAction)
    {
        QMimeData data;
        QList<QUrl> urls;
        for (const QString &path : paths)
            urls.append(QUrl::fromLocalFile(path));
        data.setUrls(urls);
        const auto actions = Qt::CopyAction | Qt::MoveAction;
        QDragEnterEvent enter(p.toPoint(), actions, &data, Qt::LeftButton, {});
        QCoreApplication::sendEvent(m_window.get(), &enter);
        QDropEvent event(p, actions, &data, Qt::LeftButton, {});
        event.setDropAction(wanted);
        QCoreApplication::sendEvent(m_window.get(), &event);
        QVERIFY(event.isAccepted());
        QCOMPARE(event.dropAction(), Qt::CopyAction); // or the original would be deleted
    }

private slots:
    void init()
    {
        m_window = std::make_unique<QQuickWindow>();
        m_window->resize(800, 600);
        m_doc = std::make_unique<BoardDocument>();
        m_canvas = std::make_unique<BoardCanvas>();
        m_canvas->setParentItem(m_window->contentItem());
        m_canvas->setSize({800, 600});
        m_canvas->setPalette({Qt::black, Qt::red, Qt::yellow, Qt::green, Qt::blue, Qt::magenta});
        m_canvas->setAccent(Qt::red);
        m_canvas->setDocument(m_doc.get());
        m_window->show();
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        m_canvas->forceActiveFocus();
        m_steps = 0;
    }
    void cleanup()
    {
        m_canvas.reset();
        m_window.reset();
        m_doc.reset();
    }

    void penDraws()
    {
        drag({100, 100}, {300, 200});
        QCOMPARE(all().size(), 1);
        QCOMPARE(steps(), 1);
        const Element &e = all().first();
        QCOMPARE(e.type, Element::Stroke);
        QVERIFY(e.points.size() <= 3); // a straight line needs few points
        QCOMPARE(m_canvas->toItem(e.pos), QPointF(100, 100));
        QCOMPARE(m_canvas->tool(), BoardCanvas::Pen);
        QCOMPARE(m_canvas->selectionCount(), 0);
    }
    void penClickMakesADot()
    {
        click({100, 100});
        QCOMPARE(all().size(), 1);
        QCOMPARE(all().first().points.size(), 1);
        for (const auto &mesh : tessellate(all().first(), Qt::black, {}, 1))
            QVERIFY(!mesh.indices.empty());
        click({100, 100}); // a double click is two dots, not a lost one
        QCOMPARE(all().size(), 2);
    }
    void quickPenDoubleClickKeepsBoth()
    {
        doubleClick({200, 200});
        QCOMPARE(all().size(), 2);
    }
    void rectangleThenSelect()
    {
        m_canvas->setTool(BoardCanvas::Rectangle);
        m_canvas->setFilled(true);
        m_canvas->setColor(3);
        drag({300, 250}, {100, 100}); // backwards
        QCOMPARE(all().size(), 1);
        const Element e = all().first();
        QCOMPARE(e.type, Element::Rect);
        QCOMPARE(m_canvas->toItem(e.pos), QPointF(100, 100));
        QCOMPARE(e.size, QSizeF(200, 150));
        QVERIFY(e.filled);
        QCOMPARE(e.color, Element::Green);
        QCOMPARE(m_canvas->tool(), BoardCanvas::Select);
        QCOMPARE(m_canvas->selectionCount(), 1);
        QCOMPARE(steps(), 1);
    }
    void shiftMakesSquaresAndSteps()
    {
        m_canvas->setTool(BoardCanvas::Rectangle);
        drag({100, 100}, {220, 150}, Qt::ShiftModifier);
        QCOMPARE(all().last().size, QSizeF(120, 120));
        m_canvas->setTool(BoardCanvas::Arrow);
        drag({100, 300}, {300, 310}, Qt::ShiftModifier);
        QCOMPARE(all().last().type, Element::Arrow);
        QCOMPARE(all().last().size.height(), 0.0);
        m_canvas->setTool(BoardCanvas::Rectangle);
        press({400, 100});
        move({500, 120});
        QTest::keyPress(m_window.get(), Qt::Key_Shift); // pressed mid-drag
        release({500, 120}, Qt::ShiftModifier);
        QTest::keyRelease(m_window.get(), Qt::Key_Shift);
        QCOMPARE(all().last().size, QSizeF(100, 100));
    }
    void clickWithoutDragMakesNoShape()
    {
        for (const auto tool : {BoardCanvas::Rectangle, BoardCanvas::Arrow}) {
            m_canvas->setTool(tool);
            click({100, 100});
            drag({100, 100}, {101, 101});
            QVERIFY(all().isEmpty());
            QCOMPARE(m_canvas->tool(), tool);
        }
        QCOMPARE(steps(), 0);
    }
    void eraserSkipsNothingAndIsOneStep()
    {
        QList<Element> many;
        for (int i = 0; i < 10; ++i)
            many.append(box(-300 + i * 60, -20, 30, 40));
        many.append(box(-300, 200));
        put(many);
        m_canvas->setTool(BoardCanvas::Eraser);
        press(at(-320, 0));
        move(at(320, 0)); // one huge jump
        QCOMPARE(all().size(), 11); // only faded so far
        release(at(320, 0));
        QCOMPARE(all().size(), 1);
        QCOMPARE(steps(), 1);
        m_doc->undo();
        QCOMPARE(all(), many);
        QCOMPARE(m_canvas->tool(), BoardCanvas::Eraser);
    }
    void selecting()
    {
        put({box(-200, -100), box(50, -100), box(-200, 100)});
        click(at(-200, -60));
        QCOMPARE(m_canvas->selectionCount(), 1);
        click(at(50, -60), Qt::ShiftModifier);
        QCOMPARE(m_canvas->selectionCount(), 2);
        click(at(50, -60), Qt::ShiftModifier);
        QCOMPARE(m_canvas->selectionCount(), 1);
        click(at(300, 200));
        QCOMPARE(m_canvas->selectionCount(), 0);
        drag(at(-230, -130), at(170, 10));
        QCOMPARE(m_canvas->selectionCount(), 2);
        click(at(50, -60)); // picks one out of several
        QCOMPARE(m_canvas->selectionCount(), 1);
        key(Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(m_canvas->selectionCount(), 3);
        key(Qt::Key_Escape);
        QCOMPARE(m_canvas->selectionCount(), 0);
        QCOMPARE(steps(), 0);
    }
    void moving()
    {
        put({box(-200, -100), box(50, -100)});
        drag(at(-200, -60), at(-150, -30));
        QCOMPARE(all()[0].pos, QPointF(-150, -70));
        QCOMPARE(all()[1].pos, QPointF(50, -100));
        QCOMPARE(steps(), 1);
        QCOMPARE(m_canvas->selectionCount(), 1);
        drag(at(-100, -30), at(-90, -30)); // from inside the box, off the outline
        QCOMPARE(all()[0].pos, QPointF(-140, -70));
        drag(at(-140, -30), at(-138, -30)); // too short to be a drag
        QCOMPARE(all()[0].pos, QPointF(-140, -70));
        QCOMPARE(steps(), 1);
    }
    void altDragDuplicates()
    {
        put({box(-200, -100)});
        drag(at(-200, -60), at(0, -60), Qt::AltModifier);
        QCOMPARE(all().size(), 2);
        QCOMPARE(all()[0].pos, QPointF(-200, -100));
        QCOMPARE(all()[1].pos, QPointF(0, -100));
        QVERIFY(all()[0].id != all()[1].id);
        QCOMPARE(m_canvas->selectionCount(), 1);
        QCOMPARE(steps(), 1);
    }
    void resizing()
    {
        put({box(-100, -100, 200, 100)});
        click(at(-100, -50));
        drag(at(109, 9), at(159, 59)); // bottom right handle
        QCOMPARE(all()[0].pos, QPointF(-100, -100));
        QCOMPARE(all()[0].size, QSizeF(250, 150));
        QCOMPARE(steps(), 1);
        drag(at(-109, -25), at(-59, -25)); // left handle
        QCOMPARE(all()[0].pos, QPointF(-50, -100));
        QCOMPARE(all()[0].size, QSizeF(200, 150));
        drag(at(159, 59), at(359, 59), Qt::ShiftModifier); // keeps proportions
        QCOMPARE(all()[0].size, QSizeF(400, 300));
        drag(at(359, 209), at(-390, -290)); // past the opposite corner: small, never inverted
        QVERIFY(all()[0].size.width() >= 1 && all()[0].size.height() >= 1);
        QVERIFY(all()[0].size.width() <= 5);
        QCOMPARE(steps(), 3);
    }
    void arrowEndsMoveAlone()
    {
        Element a = box(-100, 0, 200, 0);
        a.type = Element::Arrow;
        put({a});
        click(at(0, 0));
        drag(at(100, 0), at(100, 100));
        QCOMPARE(all()[0].pos, QPointF(-100, 0));
        QCOMPARE(all()[0].size, QSizeF(200, 100));
        drag(at(-100, 0), at(-50, 50));
        QCOMPARE(all()[0].pos, QPointF(-50, 50));
        QCOMPARE(all()[0].size, QSizeF(150, 50));
        QCOMPARE(steps(), 2);
    }
    void flatThingsResize()
    {
        Element line;
        line.id = newElementId();
        line.pos = {-100, 0};
        line.points = {{0, 0}, {200, 0}};
        put({line});
        click(at(0, 0));
        drag(at(109, 0), at(209, 40));
        QCOMPARE(all()[0].bounds().width(), 300.0);
        QCOMPARE(all()[0].bounds().height(), 0.0);
    }
    void nudgeDeleteDuplicate()
    {
        put({box(0, 0)});
        key(Qt::Key_A, Qt::ControlModifier);
        key(Qt::Key_Right);
        QCOMPARE(all()[0].pos, QPointF(2, 0));
        key(Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(all()[0].pos, QPointF(2, -20));
        key(Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(all().size(), 2);
        QCOMPARE(m_canvas->selectionCount(), 1);
        key(Qt::Key_Delete);
        QCOMPARE(all().size(), 1);
        QCOMPARE(m_canvas->selectionCount(), 0);
        QCOMPARE(steps(), 4);
        key(Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(all().size(), 2);
        key(Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(all().size(), 1);
        key(Qt::Key_Z, Qt::ControlModifier);
        key(Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(all().size(), 1);
    }
    void clipboard()
    {
        put({box(0, 0), note(0, 200, "hi")});
        m_canvas->selectAll();
        key(Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("hi"));
        key(Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(all().size(), 4);
        QCOMPARE(m_canvas->selectionCount(), 2);
        QCOMPARE(all()[3].pos - all()[2].pos, QPointF(0, 200));
        const QPointF first = all()[2].pos;
        key(Qt::Key_V, Qt::ControlModifier);
        QVERIFY(all()[4].pos != first); // not hidden exactly on top
        key(Qt::Key_X, Qt::ControlModifier);
        QCOMPARE(all().size(), 4);
        QCOMPARE(steps(), 3);
        QGuiApplication::clipboard()->setText("plain\r\nwords\n");
        key(Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(all().last().type, Element::Text);
        QCOMPARE(all().last().text, QStringLiteral("plain\nwords"));
        QVERIFY(all().last().size.height() > all().last().fontSize * 2);
        auto *junk = new QMimeData;
        junk->setData("application/x-scrapbook-elements+json", "[1,{\"type\":\"??\"},null");
        QGuiApplication::clipboard()->setMimeData(junk);
        const auto before = all();
        key(Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(all(), before);
    }
    void pastedPicture()
    {
        put({});
        const QString path = picture("wide.png", 1000, 500);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        auto *data = new QMimeData;
        data->setData("image/png", bytes);
        QGuiApplication::clipboard()->setMimeData(data);
        m_canvas->setTool(BoardCanvas::Pen);
        move({400, 300}, {}, Qt::NoButton); // it goes under the pointer
        key(Qt::Key_V, Qt::ControlModifier);
        QVERIFY(m_canvas->addingPictures());
        QTRY_COMPARE(all().size(), 1);
        const Element e = all()[0];
        QCOMPARE(e.type, Element::Picture);
        QCOMPARE(e.size, QSizeF(400, 200)); // half of the view
        QCOMPARE(e.pos, QPointF(-200, -100));
        QCOMPARE(m_canvas->tool(), BoardCanvas::Select);
        QCOMPARE(m_canvas->selectionCount(), 1);
        QCOMPARE(steps(), 1);
        QFile kept(m_folder->filePath("boards/pictures/" + e.picture));
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), bytes);

        m_canvas->selectAll(); // counting the steps took the selection away

        // Style is not for pictures.
        m_canvas->setColor(Element::Red);
        m_canvas->setThickness(2);
        m_canvas->setFilled(true);
        QCOMPARE(steps(), 0);
        QCOMPARE(all()[0], e);

        m_canvas->selectAll();
        // Copied, it is an image for others and an element here.
        key(Qt::Key_C, Qt::ControlModifier);
        QCOMPARE(QGuiApplication::clipboard()->mimeData()->data("image/png"), bytes);
        QCOMPARE(QGuiApplication::clipboard()->image().size(), QSize(1000, 500));
        key(Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(all().size(), 2);
        QCOMPARE(all()[1].picture, e.picture);

        // One without a file; and small ones are not enlarged.
        QImage small(30, 20, QImage::Format_RGB32);
        small.fill(Qt::red);
        QGuiApplication::clipboard()->setImage(small);
        QVERIFY(m_canvas->pastePictures());
        QVERIFY(m_canvas->finishPictures());
        QCOMPARE(all().size(), 3);
        QCOMPARE(all()[2].size, QSizeF(30, 20));

        // Words win over a picture of them, an address does not.
        auto *words = new QMimeData;
        words->setData("image/png", bytes);
        words->setText("some words");
        QGuiApplication::clipboard()->setMimeData(words);
        QVERIFY(!m_canvas->pastePictures());
        key(Qt::Key_V, Qt::ControlModifier);
        QCOMPARE(all().last().type, Element::Text);
        auto *address = new QMimeData;
        address->setData("image/png", bytes);
        address->setText("https://example.org/a.png");
        QGuiApplication::clipboard()->setMimeData(address);
        QVERIFY(m_canvas->pastePictures());
        m_canvas->finishPictures();
        QCOMPARE(all().last().type, Element::Picture);
    }
    void droppedPictures()
    {
        put({});
        const QString text = picture("a.png", 300, 200) + ".txt";
        QFile file(text);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("no picture") > 0);
        file.close();
        drop({picture("a.png", 300, 200), text, picture("b.png", 900, 1200), picture("c.png", 50, 50)}, {300, 250});
        QVERIFY(!m_canvas->finishPictures());
        QVERIFY(m_canvas->pictureProblem().contains("a.png.txt"));
        m_canvas->forgetPictureProblem();
        QVERIFY(m_canvas->pictureProblem().isEmpty());
        QCOMPARE(all().size(), 3);
        QCOMPARE(m_canvas->selectionCount(), 3);
        QCOMPARE(steps(), 1);
        QRectF box;
        for (qsizetype i = 0; i < 3; ++i) {
            const QRectF r = all()[i].bounds();
            QCOMPARE(r, QRectF(r.toRect()));
            QVERIFY(r.width() <= 400 && r.height() <= 300);
            for (qsizetype j = 0; j < i; ++j)
                QVERIFY(!r.intersects(all()[j].bounds()));
            box |= r;
        }
        QVERIFY(QLineF(m_canvas->toItem(box.center()), QPointF(300, 250)).length() < 2);
    }
    void pictureStaysWithItsPage()
    {
        put({});
        const QString path = picture("a.png", 300, 200);
        drop({path}, {300, 250});
        m_doc->load({});
        m_canvas->setProperty("page", "two");
        QTRY_VERIFY(!m_canvas->addingPictures());
        QVERIFY(m_doc->isEmpty());
        QVERIFY(!m_canvas->pictureProblem().isEmpty());
        m_canvas->addPictures({QUrl::fromLocalFile(path)}, "one"); // chosen for the page before
        QVERIFY(!m_canvas->addingPictures());

        // Drawing goes on undisturbed when one arrives.
        m_canvas->setTool(BoardCanvas::Pen);
        drop({path}, {300, 250});
        press({100, 100});
        move({150, 150});
        QTRY_COMPARE(all().size(), 1);
        move({200, 100});
        release({250, 150});
        QCOMPARE(all().size(), 2);
        QCOMPARE(m_canvas->tool(), BoardCanvas::Pen);

        drop({path}, {300, 250});
        m_canvas.reset(); // must not wait for or touch anything gone
    }
    void picturesKeepTheirProportions()
    {
        Element e = box(-100, -50, 200, 100);
        e.type = Element::Picture;
        e.picture = QString(32, 'a') + ".png";
        put({e});
        click(at(0, 0));
        drag(at(109, 59), at(209, 59)); // bottom right
        QCOMPARE(all()[0].size, QSizeF(300, 150));
        QCOMPARE(all()[0].pos, QPointF(-100, -50));
        const QList<Element> before = all();
        drag(at(209, 25), at(300, 25)); // no handle at the side
        QCOMPARE(all()[0].size, before[0].size);
        put({e, box(200, -50, 100, 100)});
        m_canvas->selectAll();
        drag(at(309, 59), at(359, 59));
        QCOMPARE(all()[0].size, QSizeF(225, 112.5));
        put({e});
        click(at(0, 0));
        drag(at(109, 59), at(-390, -290));
        QCOMPARE(all()[0].size, QSizeF(24, 12));
    }
    void toolKeysAndForeignKeys()
    {
        const std::pair<Qt::Key, BoardCanvas::Tool> keys[] = {
            {Qt::Key_2, BoardCanvas::Pen}, {Qt::Key_V, BoardCanvas::Select}, {Qt::Key_R, BoardCanvas::Rectangle},
            {Qt::Key_4, BoardCanvas::Arrow}, {Qt::Key_T, BoardCanvas::Text}, {Qt::Key_E, BoardCanvas::Eraser},
            {Qt::Key_P, BoardCanvas::Pen}, {Qt::Key_1, BoardCanvas::Select}};
        for (const auto &[k, tool] : keys) {
            key(k);
            QCOMPARE(m_canvas->tool(), tool);
        }
        const std::pair<Qt::Key, Qt::KeyboardModifiers> foreign[] = {
            {Qt::Key_1, Qt::ControlModifier}, {Qt::Key_2, Qt::ControlModifier}, {Qt::Key_Comma, Qt::ControlModifier},
            {Qt::Key_N, Qt::ControlModifier}, {Qt::Key_F, Qt::ControlModifier}, {Qt::Key_Left, Qt::AltModifier},
            {Qt::Key_Escape, {}}, {Qt::Key_Q, {}}, {Qt::Key_Left, {}}, {Qt::Key_Tab, {}}};
        for (const auto &[k, mods] : foreign) {
            QKeyEvent e(QEvent::KeyPress, k, mods);
            e.accept();
            QCoreApplication::sendEvent(m_canvas.get(), &e);
            QVERIFY2(!e.isAccepted(), qPrintable(QKeySequence(k | mods).toString()));
        }
        QCOMPARE(m_canvas->tool(), BoardCanvas::Select);
    }
    void panAndZoom()
    {
        put({box(0, 0)});
        const QPointF before = at(0, 0);
        drag({400, 300}, {450, 320}, {}, Qt::MiddleButton);
        QCOMPARE(at(0, 0), before + QPointF(50, 20));
        QTest::keyPress(m_window.get(), Qt::Key_Space);
        drag({400, 300}, {350, 280});
        QTest::keyRelease(m_window.get(), Qt::Key_Space);
        QCOMPARE(at(0, 0), before);
        wheel({200, 200}, {10, -30}, {}, {}, Qt::ScrollUpdate);
        QCOMPARE(at(0, 0), before + QPointF(10, -30));
        // A Mac glides on: still a move when a key is pressed by then, and nothing after a zoom.
        wheel({200, 200}, {0, 5}, {0, 10}, Qt::ControlModifier, Qt::ScrollMomentum);
        QCOMPARE(at(0, 0), before + QPointF(10, -25));
        QCOMPARE(m_canvas->zoom(), 1.0);
        wheel({200, 200}, {}, {}, Qt::ControlModifier, Qt::ScrollBegin);
        wheel({200, 200}, {0, 50}, {0, 100}, {}, Qt::ScrollMomentum);
        QCOMPARE(at(0, 0), before + QPointF(10, -25));
        wheel({200, 200}, {0, -5}, {}, {}, Qt::ScrollUpdate);
        const QPointF under = m_canvas->toBoard({200, 200});
        wheel({200, 200}, {}, {0, 120}, {}, Qt::NoScrollPhase);
        QVERIFY(m_canvas->zoom() > 1.1);
        QVERIFY((m_canvas->toBoard({200, 200}) - under).manhattanLength() < 1e-6);
        for (int i = 0; i < 60; ++i)
            wheel({200, 200}, {}, {0, 120}, Qt::ControlModifier, Qt::ScrollUpdate);
        QCOMPARE(m_canvas->zoom(), 8.0);
        for (int i = 0; i < 90; ++i)
            wheel({200, 200}, {}, {0, -120}, {}, Qt::NoScrollPhase);
        QCOMPARE(m_canvas->zoom(), 0.1);
        key(Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(m_canvas->zoom(), 1.0);
        QCOMPARE(at(50, 40), QPointF(400, 300));
        key(Qt::Key_Plus, Qt::ControlModifier);
        key(Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(m_canvas->zoom(), 1.0);
        QCOMPARE(steps(), 0);
    }
    void fitting()
    {
        put({box(-2000, -500, 4000, 1000)});
        m_canvas->zoomToFit();
        QVERIFY(QRectF(0, 0, 800, 600).contains(QRectF(at(-2000, -500), at(2000, 500))));
        put({box(0, 0, 10, 10)});
        m_canvas->zoomToFit();
        QCOMPARE(m_canvas->zoom(), 1.0);
    }
    void grabLostMidDragKeepsTheResultOnce()
    {
        press({100, 100});
        move({200, 200});
        m_canvas->ungrabMouse();
        QCOMPARE(all().size(), 1);
        move({300, 300});
        release({300, 300});
        QCOMPARE(all().size(), 1);
        QCOMPARE(steps(), 1);
    }
    void focusLostMidDrag()
    {
        put({box(-200, -100)});
        press(at(-200, -60));
        move(at(-100, -60));
        m_canvas->setFocus(false);
        QCOMPARE(all()[0].pos, QPointF(-100, -100));
        move(at(0, -60));
        release(at(0, -60));
        QCOMPARE(all()[0].pos, QPointF(-100, -100));
        QCOMPARE(steps(), 1);
    }
    void escapeAndUndoDuringADrag()
    {
        const auto start = QList<Element>{box(-200, -100)};
        for (const bool undo : {false, true}) {
            put(start);
            press(at(-200, -60));
            move(at(-100, -60));
            key(undo ? Qt::Key_Z : Qt::Key_Escape, undo ? Qt::ControlModifier : Qt::NoModifier);
            move(at(0, -60));
            release(at(0, -60));
            QCOMPARE(all(), start);
            QCOMPARE(steps(), 0);
        }
        m_canvas->setTool(BoardCanvas::Pen);
        press({10, 10});
        move({100, 100});
        key(Qt::Key_Escape);
        release({100, 100});
        QCOMPARE(all(), start);
    }
    void changesFromOutsideDuringADrag()
    {
        put({box(-200, -100), box(50, 100)});
        const QString id = all()[0].id;
        press(at(-200, -60));
        move(at(-100, -60));
        m_doc->remove({id}); // the dragged one vanishes
        QCOMPARE(m_canvas->selectionCount(), 0);
        move(at(0, -60));
        release(at(0, -60));
        QCOMPARE(all().size(), 1);
        QCOMPARE(all()[0].pos, QPointF(50, 100));

        click(at(50, 140));
        press(at(159, 189)); // resizing
        move(at(200, 200));
        m_doc->load({box(0, 0)}); // another board arrives
        move({300, 300});
        release({300, 300});
        QCOMPARE(all().size(), 1);
        QCOMPARE(all()[0].size, QSizeF(100, 80));
        QVERIFY(!m_doc->canUndo());

        m_canvas->setTool(BoardCanvas::Eraser);
        press(at(0, 0));
        m_doc->load({box(0, 0)});
        release(at(0, 0));
        QCOMPARE(all().size(), 1);
    }
    void documentDeletedMidDrag()
    {
        put({box(-200, -100)});
        press(at(-200, -60));
        move(at(-100, -60));
        m_doc.reset();
        move({300, 300});
        release({300, 300});
        for (const auto k : {Qt::Key_Delete, Qt::Key_Left, Qt::Key_Escape})
            key(k);
        key(Qt::Key_V, Qt::ControlModifier);
        key(Qt::Key_A, Qt::ControlModifier);
        key(Qt::Key_D, Qt::ControlModifier);
        for (const auto tool : {BoardCanvas::Pen, BoardCanvas::Rectangle, BoardCanvas::Text, BoardCanvas::Eraser}) {
            m_canvas->setTool(tool);
            drag({100, 100}, {200, 200});
        }
        QTest::qWait(30);
    }
    void notEditable()
    {
        const QList<Element> start{box(-200, -100), note(0, 0, "x")};
        put(start);
        m_canvas->setProperty("editable", false);
        click(at(-200, -60));
        QCOMPARE(m_canvas->selectionCount(), 1);
        drag(at(-200, -60), at(0, 100));
        drag(at(-92, -12), at(0, 100));
        doubleClick(at(10, 10));
        for (const auto k : {Qt::Key_Delete, Qt::Key_Right, Qt::Key_P})
            key(k);
        for (const auto k : {Qt::Key_X, Qt::Key_V, Qt::Key_D, Qt::Key_Z})
            key(k, Qt::ControlModifier);
        m_canvas->setColor(2);
        for (const auto tool : {BoardCanvas::Pen, BoardCanvas::Eraser, BoardCanvas::Text}) {
            m_canvas->setTool(tool);
            drag(at(-250, -60), at(100, 20));
        }
        QCOMPARE(all(), start);
        QVERIFY(!m_doc->canUndo());
        wheel({200, 200}, {}, {0, 120}, {}, Qt::NoScrollPhase);
        QVERIFY(m_canvas->zoom() > 1);
    }
    void styleFollowsAndChangesTheSelection()
    {
        Element a = box(-200, -100), b = box(50, -100);
        a.color = Element::Blue;
        a.thickness = 2;
        put({a, b});
        click(at(-200, -60));
        QCOMPARE(m_canvas->color(), int(Element::Blue));
        QCOMPARE(m_canvas->thickness(), 2);
        QCOMPARE(steps(), 0); // adopting is not restyling
        m_canvas->selectAll();
        m_canvas->setColor(Element::Red);
        QCOMPARE(all()[0].color, Element::Red);
        QCOMPARE(all()[1].color, Element::Red);
        QCOMPARE(steps(), 1);
        m_canvas->setFilled(true);
        QVERIFY(all()[1].filled);
        m_canvas->setColor(99);
        QCOMPARE(m_canvas->color(), int(Element::Red));
    }
    void textProtocol()
    {
        put({});
        QSignalSpy asked(m_canvas.get(), &BoardCanvas::textEditRequested);
        m_canvas->setTool(BoardCanvas::Text);
        click({300, 300});
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked[0][0].toString(), QString());
        const QPointF pos = asked[0][1].toPointF();
        m_canvas->commitText("wrong id", pos, "no", {});
        QVERIFY(all().isEmpty());
        m_canvas->commitText({}, pos, QStringLiteral("a\u2028b"), {1, 1});
        QCOMPARE(all().size(), 1);
        QCOMPARE(all()[0].text, QStringLiteral("a\nb"));
        QVERIFY(all()[0].size.height() > 30);
        QCOMPARE(m_canvas->tool(), BoardCanvas::Select);
        QCOMPARE(m_canvas->selectionCount(), 1);
        m_canvas->commitText({}, pos, "twice", {});
        QCOMPARE(all().size(), 1);

        const QPointF middle = m_canvas->toItem(all()[0].bounds().center());
        doubleClick(middle);
        QCOMPARE(asked.count(), 2);
        QCOMPARE(asked[1][0].toString(), all()[0].id);
        m_canvas->commitText(all()[0].id, all()[0].pos, all()[0].text, {});
        QCOMPARE(steps(), 1); // unchanged text adds no step
        doubleClick(middle);
        m_canvas->commitText(all()[0].id, all()[0].pos, "  \n", {});
        QVERIFY(all().isEmpty());
        doubleClick({100, 100}); // empty canvas
        QCOMPARE(asked.count(), 4);
        m_canvas->commitText({}, {}, "", {});
        QVERIFY(all().isEmpty());
    }
    void enormousTextIsKept()
    {
        put({});
        m_canvas->setTool(BoardCanvas::Text);
        click({300, 300});
        const QString blob(1'000'000, u'W'); // one line, wider than a board allows
        m_canvas->commitText({}, {0, 0}, blob, {});
        QCOMPARE(all().size(), 1);
        QVERIFY(all()[0].text == blob);
    }
    void textWhoseOriginalVanishedIsKept()
    {
        put({note(0, 0, "old")});
        const QString id = all()[0].id;
        doubleClick(at(10, 10));
        m_doc->remove({id});
        m_canvas->commitText(id, {0, 0}, "newer", {});
        QCOMPARE(all().size(), 1);
        QCOMPARE(all()[0].text, QStringLiteral("newer"));
    }
    void idleDoesNotRepaint()
    {
        put({box(0, 0), note(0, 0, "x")});
        m_canvas->selectAll();
        QTest::qWait(400);
        QSignalSpy frames(m_window.get(), &QQuickWindow::frameSwapped);
        QTest::qWait(400);
        QVERIFY2(frames.count() <= 1, qPrintable(QString::number(frames.count())));
    }
    void longStrokesAreSplitNotCut()
    {
        Element e;
        e.thickness = 2;
        for (int i = 0; i < 20000; ++i)
            e.points.append({i * 2.0, (i % 2) * 9.0});
        const auto meshes = tessellate(e, Qt::black, {}, 2);
        QVERIFY(meshes.size() > 1);
        float right = 0;
        bool inRange = true;
        for (const Mesh &m : meshes) {
            QVERIFY(m.vertices.size() <= 65535);
            for (const quint16 i : m.indices)
                inRange = inRange && i < m.vertices.size();
            for (const auto &v : m.vertices)
                right = std::max(right, v.x);
        }
        QVERIFY(inRange);
        QVERIFY(right >= 39998);
    }
    void sketchIsStable()
    {
        const Element e = box(0, 0);
        QCOMPARE(outline(e), outline(e));
        Element other = e;
        other.seed = 8;
        QVERIFY(outline(e) != outline(other));
    }
    void anythingOddDraws()
    {
        QList<Element> odd{box(0, 0, 0, 0, true), box(0, 0, 0, 50), box(1e6, 1e6, 1e6, 1e6, true), note(0, 0, "")};
        Element arrow = box(0, 0, 0, 0);
        arrow.type = Element::Arrow;
        odd.append(arrow);
        Element same = Element();
        same.id = newElementId();
        same.points = {{5, 5}, {5, 5}, {5, 5}};
        odd.append(same);
        put(odd);
        for (const Element &e : all())
            for (const Mesh &mesh : tessellate(e, Qt::black, Qt::red, 1))
                for (const auto &v : mesh.vertices)
                    QVERIFY(std::isfinite(v.x) && std::isfinite(v.y));
        m_canvas->selectAll();
        m_canvas->zoomToFit();
        QVERIFY(!m_window->grabWindow().isNull());
    }
    void nothingIsDraggedOutOfView()
    {
        put({box(0, 0, 100, 80, true)});
        m_canvas->setTool(BoardCanvas::Select);
        const auto shown = [&] {
            return QRectF(m_canvas->toBoard({0, 0}), m_canvas->toBoard({m_canvas->width(), m_canvas->height()})).contains(all()[0].bounds());
        };
        for (const QPointF to : {QPointF(-3000, 0), QPointF(3000, 0), QPointF(0, -3000), QPointF(0, 3000), QPointF(-900, -900)}) {
            const QPointF at = m_canvas->toItem(all()[0].bounds().center());
            const QPointF before = all()[0].pos;
            drag(at, at + to);
            QVERIFY(all()[0].pos != before);
            QVERIFY(shown());
            QCOMPARE(all()[0].size, QSizeF(100, 80));
        }
        // One that is partly outside can come back, and does not jump.
        put({box(0, 0, 100, 80, true)});
        m_canvas->setTool(BoardCanvas::Select);
        Element e = all()[0];
        e.pos = m_canvas->toBoard({-50, 200});
        put({e});
        const double x = all()[0].pos.x();
        const QPointF at = m_canvas->toItem(e.pos) + QPointF(70, 40);
        drag(at, at + QPointF(-60, 20));
        QCOMPARE(all()[0].pos.x(), x);
        drag(at + QPointF(0, 20), at + QPointF(100, 20));
        QCOMPARE(all()[0].pos.x(), x + 100);
    }
    void wordsFromTheNotes()
    {
        put({});
        const auto drop = [&](const QString &text, QPointF p) {
            QMimeData data;
            data.setData("application/x-scrapbook-words", "1");
            data.setText(text);
            QDragEnterEvent enter(p.toPoint(), Qt::CopyAction, &data, Qt::LeftButton, {});
            QCoreApplication::sendEvent(m_window.get(), &enter);
            QDropEvent event(p, Qt::CopyAction, &data, Qt::LeftButton, {});
            QCoreApplication::sendEvent(m_window.get(), &event);
            return event.isAccepted();
        };
        QVERIFY(drop("milk\u2029- eggs\n", {400, 300}));
        QCOMPARE(all().size(), 1);
        QCOMPARE(all()[0].type, Element::Text);
        QCOMPARE(all()[0].text, QStringLiteral("milk\n- eggs"));
        QVERIFY(std::abs(m_canvas->toItem(all()[0].bounds().center()).x() - 400) < 1);
        QCOMPARE(m_canvas->selectionCount(), 1);
        QCOMPARE(steps(), 1);
        // A long line is broken between words, loses none, and stays in view by an edge.
        const QString text = QStringLiteral("some words to put there ").repeated(12).trimmed();
        QVERIFY(drop(text, {5, 5}));
        const Element e = all().last();
        QVERIFY(e.text.contains(u'\n'));
        QCOMPARE(QString(e.text).replace(u'\n', u' '), text);
        const QRectF view(m_canvas->toBoard({0, 0}), m_canvas->toBoard({m_canvas->width(), m_canvas->height()}));
        QVERIFY(view.contains(e.bounds()));
        // An address of a file is still only words, and blanks are nothing.
        const auto count = all().size();
        drop("  \n ", {400, 300});
        QCOMPARE(all().size(), count);
        drop("file:///etc/hostname", {400, 300});
        QCOMPARE(QString(all().last().text).remove(u'\n'), QStringLiteral("file:///etc/hostname")); // where it breaks depends on the font
        // Not on a page that cannot be changed.
        const auto before = all();
        m_canvas->setProperty("editable", false);
        QVERIFY(!drop("no", {400, 300}));
        QCOMPARE(all(), before);
        m_canvas->setProperty("editable", true);
    }
    void picturesNeverChangeThePage()
    {
        QTemporaryDir folder;
        QList<Element> pictures;
        for (int i = 0; i < 2; ++i) {
            Element e = box(i * 150, 0);
            e.type = Element::Picture;
            e.picture = QString::number(i).repeated(32) + QStringLiteral(".png");
            pictures.append(e);
        }
        QImage red(300, 240, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(folder.filePath(pictures[0].picture))); // the other one is missing
        m_canvas->setProperty("pictureFolder", folder.path());
        put(pictures);
        const QList<Element> before = all();
        m_canvas->zoomToFit();
        const QPoint at = m_canvas->toItem({50, 40}).toPoint();
        // This renderer shows no drawings, but it takes the same way through the code.
        for (int i = 0; i < 20; ++i, QTest::qWait(10))
            QVERIFY(!m_window->grabWindow().isNull());
        QCOMPARE(all(), before);
        drag(at, at + QPoint(0, 60));
        m_doc->undo();
        m_canvas->setProperty("pictureFolder", QStringLiteral("/no-such-folder"));
        for (int i = 0; i < 20; ++i, QTest::qWait(10))
            QVERIFY(!m_window->grabWindow().isNull());
        QCOMPARE(all(), before);
    }

    // The real QML editor, laid over the real canvas.
    void typingInPlace()
    {
        cleanup();
        qmlRegisterType<BoardCanvas>("TestBoard", 1, 0, "BoardCanvas");
        QQmlEngine engine;
        QFile file(QFINDTESTDATA("../qml/BoardCanvasView.qml"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QQmlComponent themeSource(&engine);
        themeSource.setData("import QtQuick\nQtObject { property list<color> boardColors: ['black','red','orange','green','blue','purple'];"
                            "property color accent: 'red'; property color selection: 'pink'; property string family: 'Noto Sans' }", {});
        std::unique_ptr<QObject> theme(themeSource.create());
        QVERIFY2(theme, qPrintable(themeSource.errorString()));
        qmlRegisterSingletonInstance("TestBoard", 1, 0, "Theme", theme.get());
        QQmlComponent component(&engine);
        component.setData("import TestBoard\n" + file.readAll(), QUrl::fromLocalFile(QDir::tempPath() + "/no-such-folder/View.qml"));
        QQuickWindow window;
        window.resize(800, 600);
        std::unique_ptr<QQuickItem> view(qobject_cast<QQuickItem *>(component.create()));
        QVERIFY2(view, qPrintable(component.errorString()));
        view->setParentItem(window.contentItem());
        view->setSize({800, 600});
        auto *canvas = view->property("canvas").value<BoardCanvas *>();
        QVERIFY(canvas);
        BoardDocument doc;
        canvas->setDocument(&doc);
        window.show();
        window.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        canvas->forceActiveFocus();
        const auto type = [&](const char *text) {
            for (; *text; ++text)
                QTest::keyClick(&window, *text);
        };
        const auto editing = [&] { return view->property("editingText").toBool(); };

        canvas->setTool(BoardCanvas::Text);
        QTest::mouseClick(&window, Qt::LeftButton, {}, {200, 200});
        QVERIFY(editing());
        type("top v1");  // letters must not pick tools
        QTest::keyClick(&window, Qt::Key_Return);
        type("two");
        QTest::keyClick(&window, Qt::Key_Return, Qt::ShiftModifier);
        type("three");
        const QImage during = window.grabWindow();
        QTest::keyClick(&window, Qt::Key_Escape);
        QVERIFY(!editing());
        QCOMPARE(doc.elements().size(), 1);
        QCOMPARE(doc.elements()[0].text, QStringLiteral("top v1\ntwo\nthree"));
        QVERIFY(canvas->hasActiveFocus());
        QCOMPARE(canvas->tool(), BoardCanvas::Select);

        // The letters must not have moved: compare without the caret and handles.
        // The software renderer used offscreen cannot draw the canvas, so only with a GPU.
        if (window.rendererInterface()->graphicsApi() != QSGRendererInterface::Software) {
            canvas->setTool(BoardCanvas::Pen);
            const QImage after = window.grabWindow();
            int differing = 0, inked = 0;
            for (int y = 170; y < 330; ++y) {
                for (int x = 200; x < 330; ++x) {
                    const int a = qGray(during.pixel(x, y)), b = qGray(after.pixel(x, y));
                    inked += b < 128;
                    differing += std::abs(a - b) > 60 && qRed(during.pixel(x, y)) < 200;
                }
            }
            QVERIFY2(inked > 300, qPrintable(QString::number(inked)));
            QVERIFY2(differing < 20, qPrintable(QString::number(differing)));
        }

        canvas->setTool(BoardCanvas::Select);
        QTest::mouseDClick(&window, Qt::LeftButton, {}, {220, 200});
        QVERIFY(editing());
        type("!");
        QTest::mouseClick(&window, Qt::LeftButton, {}, {600, 500}); // clicking away commits
        QVERIFY(!editing());
        QCOMPARE(doc.elements().size(), 1);
        QCOMPARE(doc.elements()[0].text, QStringLiteral("top v1\ntwo\nthree!"));

        QTest::mouseDClick(&window, Qt::LeftButton, {}, {600, 500});
        type("kept");
        canvas->finish();
        QVERIFY(!editing());
        QCOMPARE(doc.elements().size(), 2);
        QTest::mouseDClick(&window, Qt::LeftButton, {}, {600, 100});
        type("for the old board");
        doc.load({});
        QVERIFY(!editing());
        QVERIFY(doc.isEmpty());
    }
};

QTEST_MAIN(TestBoardCanvas)
#include "test_boardcanvas.moc"
