#pragma once
#include "board/boarddocument.h"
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

struct BoardDocumentForQml {
    Q_GADGET
    QML_FOREIGN(scrapbook::BoardDocument)
    QML_NAMED_ELEMENT(BoardDocument)
    QML_UNCREATABLE("Belongs to a BoardLibrary")
};

}
