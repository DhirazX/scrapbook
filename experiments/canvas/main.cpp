#include "canvasitem.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QImage>
#include <QMouseEvent>
#include <QScreen>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QSurfaceFormat>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>

using Clock = std::chrono::steady_clock;

namespace {
double msBetween(Clock::time_point a, Clock::time_point b)
{
    return std::chrono::duration<double, std::milli>(b - a).count();
}

struct Samples {
    std::vector<double> interval, sync, render, total;
    int built = 0, rebuilt = 0, minVisible = 1 << 30, maxVisible = 0;
    qint64 vertices = 0;
};

void line(const char *name, std::vector<double> v)
{
    if (v.empty())
        return;
    std::sort(v.begin(), v.end());
    double sum = 0;
    for (double x : v)
        sum += x;
    const auto at = [&](double q) { return v[size_t(q * double(v.size() - 1))]; };
    std::printf("    %-16s avg %6.2f  p95 %6.2f  p99 %6.2f  max %6.2f ms\n",
                name, sum / double(v.size()), at(0.95), at(0.99), v.back());
}

// Collects per-frame timings. Slots run on the render thread.
class Probe
{
public:
    Probe(QQuickWindow *w, CanvasItem *c, bool waitForGpu) : m_canvas(c), m_waitForGpu(waitForGpu)
    {
        const auto direct = Qt::DirectConnection;
        QObject::connect(w, &QQuickWindow::beforeSynchronizing, w, [this] { m_syncStart = Clock::now(); }, direct);
        QObject::connect(w, &QQuickWindow::afterSynchronizing, w, [this] { m_syncEnd = Clock::now(); m_info = m_canvas->lastSync(); }, direct);
        QObject::connect(w, &QQuickWindow::beforeRendering, w, [this] {
            m_renderStart = Clock::now();
            if (auto *gl = QOpenGLContext::currentContext(); gl && m_gpu.isEmpty())
                m_gpu = reinterpret_cast<const char *>(gl->functions()->glGetString(GL_RENDERER));
        }, direct);
        QObject::connect(w, &QQuickWindow::afterRendering, w, [this] {
            m_renderEnd = Clock::now();
        }, direct);
        QObject::connect(w, &QQuickWindow::frameSwapped, w, [this] {
            // Qt submits GL commands after afterRendering, so finish only here.
            if (auto *gl = QOpenGLContext::currentContext(); gl && m_waitForGpu) {
                gl->functions()->glFinish();
                m_gpuEnd = Clock::now();
            }
            const auto now = Clock::now();
            const std::scoped_lock lock(m_mutex);
            ++m_frames;
            if (m_last != Clock::time_point{}) {
                m_s.interval.push_back(msBetween(m_last, now));
                m_s.sync.push_back(msBetween(m_syncStart, m_syncEnd));
                m_s.render.push_back(msBetween(m_renderStart, m_renderEnd));
                if (m_waitForGpu)
                    m_s.total.push_back(msBetween(m_syncStart, m_syncEnd) + msBetween(m_renderStart, m_gpuEnd));
                m_s.built += m_info.built;
                m_s.rebuilt += m_info.rebuilt;
                m_s.minVisible = std::min(m_s.minVisible, m_info.visible);
                m_s.maxVisible = std::max(m_s.maxVisible, m_info.visible);
                m_s.vertices = std::max(m_s.vertices, m_info.vertices);
            }
            m_last = now;
        }, direct);
    }
    Samples take()
    {
        const std::scoped_lock lock(m_mutex);
        m_last = {};
        return std::exchange(m_s, {});
    }
    int takeFrames()
    {
        const std::scoped_lock lock(m_mutex);
        return std::exchange(m_frames, 0);
    }
    QByteArray gpu() const { return m_gpu; }

private:
    CanvasItem *m_canvas;
    bool m_waitForGpu;
    std::mutex m_mutex;
    Clock::time_point m_syncStart, m_syncEnd, m_renderStart, m_renderEnd, m_gpuEnd, m_last;
    SyncStats m_info;
    Samples m_s;
    int m_frames = 0;
    QByteArray m_gpu;
};

struct Stage {
    const char *name;
    double seconds;
    void (*step)(CanvasItem *, double t);
};

const Stage stages[] = {
    {"warm-up (not representative)", 1.5, [](CanvasItem *c, double) { c->setView(c->world().center(), c->fitZoom()); }},
    {"everything visible, continuous pan + zoom", 5, [](CanvasItem *c, double t) {
        const QPointF wobble(std::cos(t * 2) * c->world().width() * 0.03, std::sin(t * 2) * c->world().height() * 0.03);
        c->setView(c->world().center() + wobble, c->fitZoom() * (0.9 + 0.1 * std::sin(t * 3)));
    }},
    {"settle at 100%", 1, [](CanvasItem *c, double) { c->setView(c->world().center(), 1); }},
    {"typical view at 100%, fast pan (1500 px/s)", 6, [](CanvasItem *c, double t) {
        const QRectF w = c->world();
        const double span = w.width() * 0.8, x = std::fmod(t * 1500, span * 2);
        c->setView({w.left() + w.width() * 0.1 + (x < span ? x : 2 * span - x),
                    w.center().y() + std::sin(t) * w.height() * 0.2}, 1);
    }},
    {"zoom all <-> 300% with pauses (detail rebuilds)", 8, [](CanvasItem *c, double t) {
        const double phase = std::fmod(t, 4);
        const double k = phase < 1.2 ? phase / 1.2 : phase < 2 ? 1 : phase < 3.2 ? 1 - (phase - 2) / 1.2 : 0;
        const double fit = c->fitZoom();
        c->setView(c->world().center(), fit * std::pow(3 / fit, k));
    }},
};
}

int main(int argc, char *argv[])
{
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    for (int i = 1; i < argc; ++i)
        if (qstrcmp(argv[i], "--novsync") == 0)
            format.setSwapInterval(0);
    QSurfaceFormat::setDefaultFormat(format);

    QGuiApplication app(argc, argv);
    QCommandLineParser args;
    args.addHelpOption();
    args.addOptions({{"bench", "Run the scripted benchmark and exit."},
                     {"finish", "Measure CPU+GPU work per frame; use with --novsync."},
                     {"fullscreen", "Run fullscreen."},
                     {"novsync", "Do not wait for the display."},
                     {"count", "Number of elements.", "n", "2000"},
                     {"shot", "Save fit, 100% and 400% screenshots with this prefix and exit.", "prefix"}});
    args.process(app);

    // Declared before the engine: the render thread uses it until the window is gone.
    std::optional<Probe> probeStorage;
    QQmlApplicationEngine engine;
    engine.loadFromModule("ExpCanvas", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    auto *canvas = window->findChild<CanvasItem *>("canvas");
    canvas->load(args.value("count").toInt());
    canvas->setView({700, 400}, 1);
    if (args.isSet("fullscreen"))
        window->showFullScreen();
    Probe &probe = probeStorage.emplace(window, canvas, args.isSet("finish"));

    if (args.isSet("shot")) {
        const QString prefix = args.value("shot");
        auto *timer = new QTimer(&app);
        QObject::connect(timer, &QTimer::timeout, &app, [=, step = 0]() mutable {
            const double zooms[] = {canvas->fitZoom(), 1, 4};
            if (step > 0)
                window->grabWindow().save(QStringLiteral("%1-%2.png").arg(prefix).arg(step));
            if (step == 3)
                return QCoreApplication::quit();
            if (step == 1) { // draw a wavy stroke through the real input path
                const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButtons held) {
                    QMouseEvent e(type, at, window->mapToGlobal(at), Qt::LeftButton, held, Qt::NoModifier);
                    QCoreApplication::sendEvent(window, &e);
                };
                const auto at = [](int i) { return QPointF(60 + i * 6, 420 + 60 * std::sin(i * 0.15) + i % 2); };
                canvas->setView({700, 400}, 1);
                send(QEvent::MouseButtonPress, at(0), Qt::LeftButton);
                for (int i = 1; i < 120; ++i)
                    send(QEvent::MouseMove, at(i), Qt::LeftButton);
                send(QEvent::MouseButtonRelease, at(119), Qt::NoButton);
            }
            canvas->setView(step == 0 ? canvas->world().center() : QPointF(700, 400), zooms[step]);
            ++step;
        });
        timer->start(1200);
        return app.exec();
    }

    if (args.isSet("bench")) {
        size_t stage = 0;
        Clock::time_point started{};
        QObject::connect(window, &QQuickWindow::afterAnimating, canvas, [&] {
            if (stage >= std::size(stages))
                return;
            if (args.isSet("fullscreen") && window->width() < window->screen()->size().width())
                return window->requestUpdate();
            const auto now = Clock::now();
            if (started == Clock::time_point{}) {
                std::printf("%d elements, window %dx%d, scale %.2f\n", canvas->elementCount(),
                            window->width(), window->height(), window->effectiveDevicePixelRatio());
                started = now;
            }
            double t = msBetween(started, now) / 1000;
            if (t > stages[stage].seconds) {
                const Samples s = probe.take();
                double total = 0;
                for (double x : s.interval)
                    total += x;
                std::printf("  %s\n    %zu frames, %.1f fps; elements in tree %d-%d, up to %lld vertices; built %d, rebuilt %d\n",
                            stages[stage].name, s.interval.size(), double(s.interval.size()) * 1000 / total,
                            s.minVisible, s.maxVisible, static_cast<long long>(s.vertices), s.built, s.rebuilt);
                line("frame interval", s.interval);
                line("sync (CPU)", s.sync);
                line("render (CPU)", s.render);
                line("CPU+GPU total", s.total);
                ++stage;
                started = now;
                t = 0;
                if (stage == std::size(stages)) {
                    std::printf("  GPU: %s\n", probe.gpu().constData());
                    QCoreApplication::quit();
                    return;
                }
            }
            stages[stage].step(canvas, t);
            window->requestUpdate();
        });
        return app.exec();
    }

    QTimer fps;
    QObject::connect(&fps, &QTimer::timeout, window, [&] {
        const int frames = probe.takeFrames();
        probe.take();
        // Updating the readout itself costs a frame; ignore it when idle.
        window->setProperty("fps", frames <= 1 ? 0 : frames);
    });
    fps.start(1000);
    return app.exec();
}
