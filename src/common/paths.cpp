#include "common/paths.h"

#include <QDir>
#include <QSettings>

namespace scrapbook {

bool isDevBuild()
{
#ifdef SCRAPBOOK_REAL_DATA
    return false;
#else
    return true;
#endif
}

QString dataRoot()
{
    if (const QString forced = qEnvironmentVariable("SCRAPBOOK_DATA"); !forced.isEmpty())
        return QDir(forced).absolutePath();
    const QString fallback = QDir::home().filePath(
        isDevBuild() ? QStringLiteral("Scrapbook-dev") : QStringLiteral("Scrapbook"));
    // Dev builds ignore the setting, so it can never point them at real entries.
    if (isDevBuild())
        return fallback;
    const QSettings settings(QStringLiteral("scrapbook"), QStringLiteral("scrapbook"));
    const QString chosen = settings.value(QStringLiteral("dataRoot")).toString();
    return QDir::isAbsolutePath(chosen) ? QDir::cleanPath(chosen) : fallback;
}

}
