#include "app/devshot.h"
#include "app/paperimage.h"
#include "app/singleinstance.h"
#include "common/fonts.h"
#include "common/paths.h"
#include "common/timing.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFileOpenEvent>
#include <QFont>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QUrl>

#include <functional>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {

// macOS hands over a file to open as an event, maybe before there is a window.
class FileOpener : public QObject
{
public:
    std::function<void(const QByteArray &)> open;
    QByteArray waiting;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::FileOpen)
            return QObject::eventFilter(watched, event);
        const QString file = static_cast<QFileOpenEvent *>(event)->file();
        if (!file.isEmpty()) {
            const QByteArray command = "file:" + QUrl::toPercentEncoding(file, "/");
            if (open)
                open(command);
            else
                waiting = command;
        }
        return true;
    }
};

}

int main(int argc, char *argv[])
{
    scrapbook::timing::mark("main");

#ifdef Q_OS_WIN
    // Wine never says when the screen is redrawn, and waiting for that would stop every animation.
    if (const HMODULE system = ::GetModuleHandleW(L"ntdll.dll"); system && ::GetProcAddress(system, "wine_get_version"))
        qputenv("QT_D3D_NO_VBLANK_THREAD", "1");
#endif

    // Unasked, Qt may settle for 16-bit colour, which shifts the paper and makes its grain coarse.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setRedBufferSize(8);
    format.setGreenBufferSize(8);
    format.setBlueBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);

    // Qt may consume the launcher's token; a second launch must hand it on.
    const QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN");
    QGuiApplication app(argc, argv);
    FileOpener opener;
    app.installEventFilter(&opener);
    QGuiApplication::setApplicationName(QStringLiteral("scrapbook"));
    QGuiApplication::setDesktopFileName(QStringLiteral("scrapbook"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    scrapbook::timing::mark("application ready");

    scrapbook::SingleInstance instance(scrapbook::instanceKey());
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Pages for thinking, with notes and a whiteboard side by side, and a journal."));
    parser.addHelpOption();
    const QCommandLineOption board(QStringList{QStringLiteral("new"), QStringLiteral("board")}, QStringLiteral("Open a blank page."));
    const QCommandLineOption journal(QStringLiteral("journal"), QStringLiteral("Open today's journal."));
    parser.addOptions({board, journal});
    parser.addPositionalArgument(QStringLiteral("file"), QStringLiteral("Open a Markdown or text file where it is."), QStringLiteral("[file]"));
    parser.process(app);
    QByteArray command = parser.isSet(board) ? "board" : parser.isSet(journal) ? "journal" : "";
    if (const QStringList files = parser.positionalArguments(); !files.isEmpty()) {
        // Made absolute here: the window that is open already may have started elsewhere.
        const QUrl file = QUrl::fromUserInput(files.first(), QDir::currentPath(), QUrl::AssumeLocalFile);
        if (file.isLocalFile())
            command = "file:" + QUrl::toPercentEncoding(file.toLocalFile(), "/");
    }

    const bool consumed = !token.isEmpty() && !qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN");
    if (consumed)
        qputenv("XDG_ACTIVATION_TOKEN", token);
    if (!instance.claim(command))
        return 0;
    if (consumed)
        qunsetenv("XDG_ACTIVATION_TOKEN");

    if (const QString family = scrapbook::fontFamily(scrapbook::Settings::Handwriting); !family.isEmpty())
        QGuiApplication::setFont(QFont(family, 14));

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("paper"), new scrapbook::PaperImage); // the engine's now
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{QStringLiteral("devBuild"), scrapbook::isDevBuild()},
                                 {QStringLiteral("launchCommand"), QString::fromLatin1(command)}});
    engine.loadFromModule("Scrapbook", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    scrapbook::timing::mark("interface loaded");

    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        scrapbook::timing::watchFirstFrame(window);
        scrapbook::setUpDevShot(window);
        opener.open = [window](const QByteArray &request) {
            QMetaObject::invokeMethod(window, "run", QString::fromLatin1(request));
            window->show();
            window->raise();
            window->requestActivate();
        };
        if (!opener.waiting.isEmpty())
            opener.open(opener.waiting);
        QObject::connect(&instance, &scrapbook::SingleInstance::activationRequested, window,
                         [window](const QByteArray &launchToken, const QByteArray &request) {
            // Wayland only lets a window come forward with the launcher's token.
            if (!launchToken.isEmpty())
                qputenv("XDG_ACTIVATION_TOKEN", launchToken);
            if (!request.isEmpty())
                QMetaObject::invokeMethod(window, "run", QString::fromLatin1(request));
            window->show();
            window->raise();
            window->requestActivate();
        });
    }

    return app.exec();
}
