#pragma once
#include "board/boarddocument.h"
#include "common/fonts.h"
#include "common/settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QQmlEngine>
#include <QUrl>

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

// QML knows files only by address. Taking those apart by hand goes wrong with C:/ and %.
class Paths : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    Q_INVOKABLE QUrl url(const QString &path) const { return QUrl::fromLocalFile(path); }
    Q_INVOKABLE QString local(const QUrl &url) const { return url.toLocalFile(); }
    // As people write it on this system.
    Q_INVOKABLE QString shown(const QString &path) const
    {
#ifdef Q_OS_WIN
        return QDir::toNativeSeparators(path);
#else
        const QString home = QDir::homePath();
        return path == home || path.startsWith(home + u'/') ? u'~' + path.mid(home.size()) : path;
#endif
    }
};

struct BoardDocumentForQml {
    Q_GADGET
    QML_FOREIGN(scrapbook::BoardDocument)
    QML_NAMED_ELEMENT(BoardDocument)
    QML_UNCREATABLE("Belongs to a BoardLibrary")
};

}
