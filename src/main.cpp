#include "app/devshot.h"
#include "app/singleinstance.h"
#include "common/fonts.h"
#include "common/paths.h"
#include "common/timing.h"

#include <QFont>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>

int main(int argc, char *argv[])
{
    scrapbook::timing::mark("main");

    // Qt may consume the launcher's token; a second launch must hand it on.
    const QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN");
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("scrapbook"));
    QGuiApplication::setDesktopFileName(QStringLiteral("scrapbook"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    scrapbook::timing::mark("application ready");

    scrapbook::SingleInstance instance(scrapbook::instanceKey());
    const bool consumed = !token.isEmpty() && !qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN");
    if (consumed)
        qputenv("XDG_ACTIVATION_TOKEN", token);
    if (!instance.claim())
        return 0;
    if (consumed)
        qunsetenv("XDG_ACTIVATION_TOKEN");

    if (const QString family = scrapbook::loadHandwritingFont(); !family.isEmpty())
        QGuiApplication::setFont(QFont(family, 14));

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{QStringLiteral("devBuild"), scrapbook::isDevBuild()}});
    engine.loadFromModule("Scrapbook", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    scrapbook::timing::mark("interface loaded");

    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
        scrapbook::timing::watchFirstFrame(window);
        scrapbook::setUpDevShot(window);
        QObject::connect(&instance, &scrapbook::SingleInstance::activationRequested, window,
                         [window](const QByteArray &launchToken) {
            // Wayland only lets a window come forward with the launcher's token.
            if (!launchToken.isEmpty())
                qputenv("XDG_ACTIVATION_TOKEN", launchToken);
            window->show();
            window->raise();
            window->requestActivate();
        });
    }

    return app.exec();
}
