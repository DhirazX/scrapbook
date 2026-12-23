#include "common/fonts.h"

#include <QDebug>
#include <QFontDatabase>
#include <QMap>

namespace scrapbook {
namespace {

QStringList filesOf(Settings::WritingFont font)
{
    switch (font) {
    case Settings::Serif:
        return {QStringLiteral("LiberationSerif-Regular"), QStringLiteral("LiberationSerif-Bold"),
                QStringLiteral("LiberationSerif-Italic"), QStringLiteral("LiberationSerif-BoldItalic")};
    case Settings::NerdFont:
        return {QStringLiteral("FantasqueSansMNerdFont-Regular"), QStringLiteral("FantasqueSansMNerdFont-Bold"),
                QStringLiteral("FantasqueSansMNerdFont-Italic"), QStringLiteral("FantasqueSansMNerdFont-BoldItalic")};
    case Settings::Handwriting:
        break;
    }
    return {QStringLiteral("Excalifont-Regular")};
}

QString load(Settings::WritingFont font)
{
    QString family;
    for (const QString &name : filesOf(font)) {
        const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/assets/fonts/%1.ttf").arg(name));
        const QStringList families = QFontDatabase::applicationFontFamilies(id);
        if (families.isEmpty())
            qWarning() << "Could not load the bundled font" << name;
        else if (family.isEmpty())
            family = families.first();
    }
    return family;
}

}

QString fontFamily(Settings::WritingFont font)
{
    static QMap<Settings::WritingFont, QString> loaded;
    if (!loaded.contains(font))
        loaded.insert(font, load(font));
    const QString family = loaded.value(font);
    return family.isEmpty() && font != Settings::Handwriting ? fontFamily(Settings::Handwriting) : family;
}

}
