// Phase 0 experiment. Usage:
//   exp_editor                 try it by hand (nothing is saved)
//   exp_editor --shot out.png  save a picture and quit
//   exp_editor --check         type and undo, confirm the text is untouched, quit
//   exp_editor --bench         typing speed in a 5,000-word entry
#include "common/fonts.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <vector>

namespace {

void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

void press(QQuickWindow *window, int key, const QString &text = {},
           Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    QKeyEvent down(QEvent::KeyPress, key, mods, text);
    QKeyEvent up(QEvent::KeyRelease, key, mods, text);
    QCoreApplication::sendEvent(window, &down);
    QCoreApplication::sendEvent(window, &up);
}

void type(QQuickWindow *window, const QString &text)
{
    for (const QChar c : text)
        press(window, c == u'\n' ? Qt::Key_Return : 0, c == u'\n' ? QStringLiteral("\r") : QString(c));
}

int check(QQuickWindow *window, QQuickItem *editor, const QString &original)
{
    const auto text = [&] { return editor->property("text").toString(); };
    bool ok = true;
    const auto expect = [&](const char *what, bool passed) {
        std::printf("%s  %s\n", passed ? "ok  " : "FAIL", what);
        ok = ok && passed;
    };
    const auto lineCount = [&] { return editor->property("lineCount").toInt(); };
    const auto onGrid = [&] { return qAbs(editor->property("contentHeight").toReal() - 38.0 * lineCount()) < 0.5; };

    expect("loaded text is unchanged", text() == original);
    expect("every line is 38 px tall", onGrid());
    editor->setProperty("cursorPosition", int(original.size()));
    const QString added = QStringLiteral("\n# New **heading**\nplain *text* here");
    type(window, added);
    wait(50);
    expect("typed text is stored exactly", text() == original + added);
    expect("new lines keep the ruled height", onGrid());
    for (int i = 0; i < 200 && text() != original; ++i)
        press(window, Qt::Key_Z, {}, Qt::ControlModifier);
    expect("undo returns to the original", text() == original);
    press(window, Qt::Key_Z, {}, Qt::ControlModifier);
    expect("extra undo does not go past loading", text() == original);
    return ok ? 0 : 1;
}

// CPU time used by the calling thread, which excludes waiting for the display.
qint64 threadCpuNs()
{
    timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return qint64(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}

// Waits for the next frame to reach the display. False if none came in 100 ms.
bool waitForFrame(QQuickWindow *window)
{
    QEventLoop loop;
    QObject::connect(window, &QQuickWindow::frameSwapped, &loop, &QEventLoop::quit, Qt::QueuedConnection);
    QTimer::singleShot(100, &loop, [&loop] { loop.exit(1); });
    return loop.exec() == 0;
}

void bench(QQuickWindow *window, QQuickItem *editor, const char *where, int position)
{
    editor->setProperty("cursorPosition", position);
    wait(400);
    QElapsedTimer clock;
    clock.start();
    // Written on the render thread, read after the frame has been swapped.
    std::atomic<qint64> syncStart{0}, renderEnd{0}, cpuStart{0}, cpuEnd{0};
    QObject scope;
    QObject::connect(window, &QQuickWindow::beforeSynchronizing, &scope, [&] {
        syncStart = clock.nsecsElapsed();
        cpuStart = threadCpuNs();
    }, Qt::DirectConnection);
    QObject::connect(window, &QQuickWindow::afterRendering, &scope, [&] {
        renderEnd = clock.nsecsElapsed();
        cpuEnd = threadCpuNs();
    }, Qt::DirectConnection);

    std::vector<double> handling, frame, latency;
    const QString words = QStringLiteral("some **bold** words and *more* of them ");
    int missed = 0;
    for (int i = 0; i < 120; ++i) {
        wait(i % 17); // vary where in the display's refresh cycle the key lands
        const qint64 start = clock.nsecsElapsed();
        press(window, 0, QString(words[i % words.size()]));
        const double key = double(clock.nsecsElapsed() - start) / 1e6;
        missed = waitForFrame(window) ? 0 : missed + 1;
        if (missed == 5) {
            std::printf("  stopped: the window is not being shown\n");
            break;
        }
        if (syncStart < start || renderEnd < syncStart)
            continue;
        handling.push_back(key);
        frame.push_back(double(cpuEnd - cpuStart) / 1e6);
        latency.push_back(double(renderEnd - start) / 1e6);
    }
    const auto report = [&](const char *name, std::vector<double> v) {
        if (v.empty()) {
            std::printf("  %-28s no samples\n", name);
            return;
        }
        std::ranges::sort(v);
        std::printf("  %-28s median %5.2f ms   p95 %5.2f ms   max %5.2f ms   (n=%zu)\n", name,
                    v[v.size() / 2], v[v.size() * 95 / 100], v.back(), v.size());
    };
    std::printf("typing at the %s\n", where);
    report("work: handling the key", handling);
    report("work: drawing (CPU)", frame);
    report("elapsed, with display wait", latency);
}

}

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    if (const QString family = scrapbook::loadHandwritingFont(); !family.isEmpty())
        QGuiApplication::setFont(QFont(family));

    const QStringList args = app.arguments();
    QFile file(QStringLiteral(":/qt/qml/EditorExperiment/sample.md"));
    if (!file.open(QIODevice::ReadOnly))
        return 1;
    QString text = QString::fromUtf8(file.readAll());
    const bool benching = args.contains(QStringLiteral("--bench"));
    if (benching) {
        const QString once = text;
        while (text.split(QRegularExpression(QStringLiteral("\\s+"))).size() < 5000)
            text += u'\n' + once;
    }

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("initialText"), text}});
    engine.loadFromModule("EditorExperiment", "EditorMain");
    if (engine.rootObjects().isEmpty())
        return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    auto *editor = window->property("editor").value<QQuickItem *>();

    if (const auto i = args.indexOf(QStringLiteral("--shot")); i >= 0 && i + 1 < args.size()) {
        wait(500);
        return window->grabWindow().save(args[i + 1]) ? 0 : 1;
    }
    if (args.contains(QStringLiteral("--check"))) {
        wait(300);
        return check(window, editor, text);
    }
    if (benching) {
        wait(500);
        std::printf("%lld words, %lld characters\n",
                    qlonglong(text.split(QRegularExpression(QStringLiteral("\\s+"))).size()),
                    qlonglong(text.size()));
        bench(window, editor, "start", 0);
        bench(window, editor, "middle", int(text.size() / 2));
        bench(window, editor, "end", int(text.size()));
        return 0;
    }
    return app.exec();
}
