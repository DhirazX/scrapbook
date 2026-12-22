#include "common/fonts.h"
#include "common/timing.h"

#include <QFont>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>

int main(int argc, char *argv[])
{
    scrapbook::timing::mark("main");

    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("scrapbook"));
    QGuiApplication::setDesktopFileName(QStringLiteral("scrapbook"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    scrapbook::timing::mark("application ready");

    if (const QString family = scrapbook::loadHandwritingFont(); !family.isEmpty())
        QGuiApplication::setFont(QFont(family, 14));

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Scrapbook", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    scrapbook::timing::mark("interface loaded");

    if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
        scrapbook::timing::watchFirstFrame(window);

    return app.exec();
}
