#pragma once
#include "board/boarddocument.h"
#include "common/fonts.h"
#include "common/settings.h"

#include <QCoreApplication>
#include <QQmlEngine>

namespace scrapbook {

// The one Settings object, shared by C++ and QML.
inline Settings *sharedSettings()
{
    static auto *settings = new Settings(QCoreApplication::instance());
    return settings;
}

struct SettingsForQml {
    Q_GADGET
    QML_FOREIGN(scrapbook::Settings)
    QML_SINGLETON
    QML_NAMED_ELEMENT(Settings)
public:
    static Settings *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(sharedSettings(), QJSEngine::CppOwnership);
        return sharedSettings();
    }
};

class Fonts : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    // Loads the font if need be, so ask only for one that is about to be shown.
    Q_INVOKABLE QString family(scrapbook::Settings::WritingFont font) const { return fontFamily(font); }
    Q_INVOKABLE QString preview(scrapbook::Settings::WritingFont font) const { return previewFamily(font); }
};

struct BoardDocumentForQml {
    Q_GADGET
    QML_FOREIGN(scrapbook::BoardDocument)
    QML_NAMED_ELEMENT(BoardDocument)
    QML_UNCREATABLE("Belongs to a BoardLibrary")
};

}
