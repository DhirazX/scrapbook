#include "app/smoothscroll.h"

#include <QElapsedTimer>
#include <QQmlComponent>
#include <QQuickView>
#include <QTest>
#include <QWheelEvent>

#include <algorithm>
#include <memory>
#include <set>

// Exported by QtGui for QtTest; takes the same route as real scrolling.
Q_GUI_EXPORT void qt_handleWheelEvent(QWindow *window, const QPointF &local, const QPointF &global, QPoint pixelDelta,
                                      QPoint angleDelta, Qt::KeyboardModifiers mods, Qt::ScrollPhase phase);

using namespace scrapbook;

class TestSmoothScroll : public QObject
{
    Q_OBJECT
    std::unique_ptr<QQuickView> view;
    QQuickItem *flick = nullptr;
    quint64 clock = 1000;

    qreal y() const { return flick->property("contentY").toReal(); }
    void send(int angle, int pixels, Qt::ScrollPhase phase)
    {
        const QPointF at(100, 100);
        QWheelEvent event(at, view->mapToGlobal(at), {0, pixels}, {0, angle}, Qt::NoButton, Qt::NoModifier, phase, false);
        event.setTimestamp(clock);
        QCoreApplication::sendEvent(view.get(), &event);
    }
    void swipe(int steps, int pixels)
    {
        send(0, 0, Qt::ScrollBegin);
        for (int i = 0; i < steps; ++i, clock += 10)
            send(pixels * 4, pixels, Qt::ScrollUpdate);
    }

private slots:
    void initTestCase()
    {
        qputenv("SCRAPBOOK_AS", "other"); // also when run on a Mac
        qmlRegisterType<SmoothScroll>("Test", 1, 0, "SmoothScroll");
    }
    void init()
    {
        view = std::make_unique<QQuickView>();
        QQmlComponent component(view->engine());
        component.setData("import QtQuick\nimport Test\nFlickable { id: f; width: 300; height: 400; contentHeight: 5000\n"
                          "boundsBehavior: Flickable.StopAtBounds\nSmoothScroll { flick: f }\n"
                          "Rectangle { width: 300; height: 5000; MouseArea { anchors.fill: parent } } }", QUrl());
        flick = qobject_cast<QQuickItem *>(component.create());
        QVERIFY2(flick, qPrintable(component.errorString()));
        view->setContent(QUrl(), nullptr, flick);
        view->resize(300, 400);
        view->show();
        QVERIFY(QTest::qWaitForWindowExposed(view.get()));
    }
    void cleanup() { view.reset(); }

    void aNotchMovesSoftly()
    {
        QList<qreal> seen;
        send(-120, 0, Qt::NoScrollPhase);
        QCOMPARE(y(), 0.0); // no jump
        for (int i = 0; i < 100 && y() < 130; ++i) {
            QTest::qWait(8);
            seen.append(y());
        }
        QCOMPARE(y(), 130.0);
        QVERIFY(std::is_sorted(seen.begin(), seen.end()));
        QVERIFY(std::set<qreal>(seen.begin(), seen.end()).size() > 5);
    }
    void notchesAddUp()
    {
        for (int i = 0; i < 3; ++i) {
            send(-120, 0, Qt::NoScrollPhase);
            QTest::qWait(30);
        }
        QTRY_COMPARE(y(), 390.0);
        send(120, 0, Qt::NoScrollPhase);
        QTRY_COMPARE(y(), 260.0);
    }
    void staysWithinThePage()
    {
        send(-120000, 0, Qt::NoScrollPhase);
        QTRY_COMPARE(y(), 4600.0);
        send(120000, 0, Qt::NoScrollPhase);
        QTRY_COMPARE(y(), 0.0);
    }
    void followsTheFingersAndGlides()
    {
        swipe(10, -10);
        QCOMPARE(y(), 150.0); // at once
        send(0, 0, Qt::ScrollEnd);
        QTRY_VERIFY(y() > 350);
        QTest::qWait(2500);
        const qreal rest = y();
        QVERIFY2(rest < 800, qPrintable(QString::number(rest)));
        QTest::qWait(100);
        QCOMPARE(y(), rest);
    }
    void aMacGlidesByItself()
    {
        qputenv("SCRAPBOOK_AS", "mac");
        init();
        qputenv("SCRAPBOOK_AS", "other");
        swipe(10, -30);
        QCOMPARE(y(), 300.0); // as far as it says
        for (int i = 0; i < 5; ++i, clock += 10)
            send(-40, -20, Qt::ScrollMomentum);
        QCOMPARE(y(), 400.0);
        send(0, 0, Qt::ScrollEnd);
        QTest::qWait(150);
        QCOMPARE(y(), 400.0);
        // The end may come before the glide. Still nothing of ours is added.
        swipe(10, -30);
        send(0, 0, Qt::ScrollEnd);
        QTest::qWait(150);
        QCOMPARE(y(), 700.0);
        send(-40, -20, Qt::ScrollMomentum);
        QCOMPARE(y(), 720.0);
        send(-40000, -20000, Qt::ScrollMomentum);
        QCOMPARE(y(), 4600.0);
        send(0, 0, Qt::ScrollEnd);
        send(-2, -5, Qt::NoScrollPhase); // a mouse that says how far
        send(20, 50, Qt::NoScrollPhase);
        QTRY_COMPARE(y(), 4550.0);
    }
    void glidesOnTheRealRoute() // where Qt sends the begin and the end twice
    {
        const QPointF at(100, 100), global = view->mapToGlobal(at);
        QElapsedTimer timer;
        timer.start();
        qt_handleWheelEvent(view.get(), at, global, {}, {}, {}, Qt::ScrollBegin);
        for (int i = 0; i < 10; ++i) {
            qt_handleWheelEvent(view.get(), at, global, {0, -10}, {0, -120}, {}, Qt::ScrollUpdate);
            QTest::qWait(10);
        }
        qt_handleWheelEvent(view.get(), at, global, {}, {}, {}, Qt::ScrollEnd);
        QCoreApplication::processEvents();
        const qint64 took = timer.elapsed();
        const qreal before = y();
        // The fingers alone get to 150. How far it glides depends on how busy the computer was.
        QTRY_VERIFY2(y() > 200, qPrintable(QStringLiteral("from %1 to %2, the swipe took %3 ms").arg(before).arg(y()).arg(took)));
    }
    void restingFingersDoNotGlide()
    {
        swipe(10, -10);
        clock += 300;
        send(0, 0, Qt::ScrollEnd);
        QTest::qWait(200);
        QCOMPARE(y(), 150.0);
    }
    void aClickStopsIt()
    {
        swipe(10, -20);
        send(0, 0, Qt::ScrollEnd);
        QTest::qWait(100);
        QTest::mousePress(view.get(), Qt::LeftButton, {}, {100, 100});
        const qreal at = y();
        QVERIFY(at > 300);
        QTest::qWait(150);
        QCOMPARE(y(), at);
        QTest::mouseRelease(view.get(), Qt::LeftButton, {}, {100, 100});
    }
    void aJumpWins()
    {
        swipe(10, -20);
        send(0, 0, Qt::ScrollEnd);
        QTest::qWait(60);
        flick->setProperty("contentY", 2000);
        QTest::qWait(150);
        QCOMPARE(y(), 2000.0);
    }
};

QTEST_MAIN(TestSmoothScroll)
#include "test_smoothscroll.moc"
