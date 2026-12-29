#include "app/devshot.h"

#include "common/paths.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDropEvent>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMimeData>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>

// Exported by QtGui for QtTest; takes the same route as real keys, shortcuts included.
Q_GUI_EXPORT void qt_handleKeyEvent(QWindow *window, QEvent::Type type, int key,
                                    Qt::KeyboardModifiers mods, const QString &text = QString(),
                                    bool autorep = false, ushort count = 1);

Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *window, const QPointF &local, const QPointF &global,
                                      Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type,
                                      Qt::KeyboardModifiers mods, int timestamp);

namespace scrapbook {

class OpenedLinks : public QObject
{
    Q_OBJECT
public:
    Q_SLOT void note(const QUrl &url)
    {
        QFile file(qEnvironmentVariable("SCRAPBOOK_SHOT") + QStringLiteral(".opened"));
        if (file.open(QIODevice::Append))
            file.write(url.toEncoded() + '\n');
    }
};

void setUpDevShot(QQuickWindow *window)
{
    const QString path = qEnvironmentVariable("SCRAPBOOK_SHOT");
    if (!isDevBuild() || path.isEmpty())
        return;
    // A test must not open a browser: what would be opened is written down instead.
    static OpenedLinks opened;
    for (const char *scheme : {"http", "https", "mailto"})
        QDesktopServices::setUrlHandler(QLatin1String(scheme), &opened, "note");
    const QStringList keys = qEnvironmentVariable("SCRAPBOOK_KEYS").split(u',', Qt::SkipEmptyParts);
    // For docs/make_pictures.py: a picture every 40 ms, named by the time.
    if (const QString film = qEnvironmentVariable("SCRAPBOOK_FILM"); !film.isEmpty()) {
        auto *camera = new QTimer(window);
        QObject::connect(camera, &QTimer::timeout, window, [window, film] {
            const QString file = QStringLiteral("%1/%2.jpg").arg(film).arg(QDateTime::currentMSecsSinceEpoch());
            QThreadPool::globalInstance()->start([image = window->grabWindow(), file] { image.save(file, "JPG", 96); });
        });
        camera->start(40);
    }
    int delay = 500; // precise timers below: coarse ones can fire out of order
    for (const QString &name : keys) {
        QTimer::singleShot(delay, Qt::PreciseTimer, window, [window, name] {
            // "click:x:y" and "drag:x1:y1:x2:y2" use the left button, in window pixels, "rclick" the right;
            // "page:x:y:id" drops a page and "pageover:x:y:id" holds it there;
            // "move:x1:y1:x2:y2" only points; "size:w:h" resizes the window.
            // "file:x:y:path" drops a file and "fileover:x:y:path" holds it there; "clip:path" puts the
            // content of a picture on the clipboard, "clipfile:path" the file; "close" closes the window.
            const QStringList parts = name.split(u':');
            if (name == u"close") {
                window->close();
                return;
            }
            if (parts.size() == 2 && parts[0].startsWith(u"clip")) {
                auto *data = new QMimeData;
                QFile file(parts[1]);
                if (parts[0] == u"clipfile")
                    data->setUrls({QUrl::fromLocalFile(parts[1])});
                else if (file.open(QIODevice::ReadOnly))
                    data->setData(QStringLiteral("image/png"), file.readAll());
                QGuiApplication::clipboard()->setMimeData(data);
                return;
            }
            if (parts.size() == 3 && parts[0] == u"size") {
                window->resize(parts[1].toInt(), parts[2].toInt());
                return;
            }
            if (parts.size() >= 4 && (parts[0].startsWith(u"page") || parts[0].startsWith(u"file"))) {
                QMimeData dragged;
                if (parts[0].startsWith(u"page"))
                    dragged.setData(QStringLiteral("application/x-scrapbook-page"), parts[3].toUtf8());
                else
                    dragged.setUrls({QUrl::fromLocalFile(parts[3])});
                const QPoint at(parts[1].toInt(), parts[2].toInt());
                QDragEnterEvent enter(at, Qt::CopyAction, &dragged, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(window, &enter);
                QDragMoveEvent over(at, Qt::CopyAction, &dragged, Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(window, &over);
                if (!parts[0].endsWith(u"over")) {
                    QDropEvent drop(at, Qt::CopyAction, &dragged, Qt::LeftButton, Qt::NoModifier);
                    QCoreApplication::sendEvent(window, &drop);
                }
                return;
            }
            // "wheel:x:y:delta", down when negative; "zoom:x:y:delta" with Ctrl held
            if (parts.size() == 4 && (parts[0] == u"wheel" || parts[0] == u"zoom")) {
                const QPointF p(parts[1].toDouble(), parts[2].toDouble());
                QWheelEvent event(p, window->mapToGlobal(p), {}, QPoint(0, parts[3].toInt()), Qt::NoButton,
                                  parts[0] == u"zoom" ? Qt::ControlModifier : Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(window, &event);
                return;
            }
            // "hold:x:y" presses, "pull:x:y" moves on and "drop:x:y" lets go, each a step of its own
            // and by the same route as a real mouse, which dragging something out needs.
            if (parts.size() == 3 && (parts[0] == u"hold" || parts[0] == u"pull" || parts[0] == u"drop")) {
                static QElapsedTimer clock;
                if (!clock.isValid())
                    clock.start();
                const QPointF p(parts[1].toDouble(), parts[2].toDouble());
                const bool hold = parts[0] == u"hold", drop = parts[0] == u"drop";
                qt_handleMouseEvent(window, p, window->mapToGlobal(p), drop ? Qt::NoButton : Qt::LeftButton,
                                    hold || drop ? Qt::LeftButton : Qt::NoButton,
                                    hold ? QEvent::MouseButtonPress : drop ? QEvent::MouseButtonRelease : QEvent::MouseMove,
                                    Qt::NoModifier, int(clock.elapsed()) + 1);
                return;
            }
            if (parts.size() == 5 && parts[0] == u"move") { // no button held
                const QPointF a(parts[1].toDouble(), parts[2].toDouble()), b(parts[3].toDouble(), parts[4].toDouble());
                for (int i = 0; i <= 12; ++i) {
                    const QPointF p = a + (b - a) * i / 12;
                    QMouseEvent event(QEvent::MouseMove, p, window->mapToGlobal(p), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                    QCoreApplication::sendEvent(window, &event);
                }
                return;
            }
            if (parts.size() >= 3) {
                const QPointF from(parts[1].toDouble(), parts[2].toDouble());
                const QPointF to = parts.size() >= 5 ? QPointF(parts[3].toDouble(), parts[4].toDouble()) : from;
                const auto used = parts[0] == u"rclick" ? Qt::RightButton : Qt::LeftButton;
                const auto send = [&](QEvent::Type type, QPointF p, Qt::MouseButton button, Qt::MouseButtons held) {
                    QMouseEvent event(type, p, window->mapToGlobal(p), button, held, Qt::NoModifier);
                    QCoreApplication::sendEvent(window, &event);
                };
                send(QEvent::MouseMove, from, Qt::NoButton, Qt::NoButton);
                send(QEvent::MouseButtonPress, from, used, used);
                for (int i = 1; from != to && i <= 12; ++i)
                    send(QEvent::MouseMove, from + (to - from) * i / 12, Qt::NoButton, used);
                send(QEvent::MouseButtonRelease, to, used, Qt::NoButton);
                return;
            }
            const QKeySequence sequence(QString(name).replace(QStringLiteral("Comma"), QStringLiteral(",")));
            if (sequence.isEmpty())
                return;
            const auto combo = sequence[0];
            // Only letters and the like carry text; a named key such as F12 must not type its name.
            const QString text = combo.keyboardModifiers() ? QString() : name == u"Space" ? QStringLiteral(" ") : name.size() != 1 ? QString() : name.toLower();
            for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease})
                qt_handleKeyEvent(window, type, combo.key(), combo.keyboardModifiers(), text);
        });
        delay += 60;
    }
    QTimer::singleShot(delay + 700, window, [window, path] {
        const bool saved = window->grabWindow().save(path);
        QCoreApplication::exit(saved ? 0 : 1);
    });
}

}

#include "devshot.moc"
