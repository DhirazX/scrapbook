#include "common/fonts.h"

#include <QDebug>
#include <QFontDatabase>

namespace scrapbook {

QString loadHandwritingFont()
{
    const int id = QFontDatabase::addApplicationFont(
        QStringLiteral(":/assets/fonts/Excalifont-Regular.ttf"));
    const QStringList families = QFontDatabase::applicationFontFamilies(id);
    if (families.isEmpty()) {
        qWarning() << "Could not load the bundled handwriting font";
        return {};
    }
    return families.first();
}

}
