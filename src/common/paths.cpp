#include "common/paths.h"

#include <QDir>

namespace scrapbook {
namespace {

QString forcedRoot()
{
    const QString forced = qEnvironmentVariable("SCRAPBOOK_DATA");
    return forced.isEmpty() ? QString() : QDir::cleanPath(QDir(forced).absolutePath());
}

}

bool isDevBuild()
{
#ifdef SCRAPBOOK_REAL_DATA
    return false;
#else
    return true;
#endif
}

QString defaultRoot()
{
    if (const QString forced = forcedRoot(); !forced.isEmpty())
        return forced;
    return QDir::home().filePath(isDevBuild() ? QStringLiteral("Scrapbook-dev") : QStringLiteral("Scrapbook"));
}

QString settingsFile()
{
    if (const QString forced = forcedRoot(); !forced.isEmpty())
        return forced + QStringLiteral("/settings.ini");
#ifdef Q_OS_WIN
    QString config = QDir::fromNativeSeparators(qEnvironmentVariable("APPDATA"));
    if (!QDir::isAbsolutePath(config))
        config = QDir::home().filePath(QStringLiteral("AppData/Roaming"));
#else
    QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (!QDir::isAbsolutePath(config))
        config = QDir::home().filePath(QStringLiteral(".config"));
#endif
    return config + (isDevBuild() ? QStringLiteral("/scrapbook-dev/settings.ini")
                                  : QStringLiteral("/scrapbook/settings.ini"));
}

QString instanceKey()
{
    if (const QString forced = forcedRoot(); !forced.isEmpty())
        return forced;
    return isDevBuild() ? QStringLiteral("scrapbook-dev") : QStringLiteral("scrapbook");
}

}
