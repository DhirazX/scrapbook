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

// Loads the first `count` files of a font that are not loaded yet; returns its family.
QString load(Settings::WritingFont font, qsizetype count)
{
    struct Loaded {
        qsizetype files = 0;
        QString family;
    };
    static QMap<Settings::WritingFont, Loaded> all;
    Loaded &loaded = all[font];
    const QStringList files = filesOf(font);
    for (; loaded.files < qMin(count, files.size()); ++loaded.files) {
        const QString &name = files[loaded.files];
        const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/assets/fonts/%1.ttf").arg(name));
        const QStringList families = QFontDatabase::applicationFontFamilies(id);
        if (families.isEmpty())
            qWarning() << "Could not load the bundled font" << name;
        else if (loaded.family.isEmpty())
            loaded.family = families.first();
    }
    return loaded.family;
}

}

QString fontFamily(Settings::WritingFont font)
{
    const QString family = load(font, filesOf(font).size());
    return family.isEmpty() && font != Settings::Handwriting ? fontFamily(Settings::Handwriting) : family;
}

QString previewFamily(Settings::WritingFont font)
{
    const QString family = load(font, 1);
    return family.isEmpty() && font != Settings::Handwriting ? previewFamily(Settings::Handwriting) : family;
}

}
