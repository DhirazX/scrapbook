#pragma once
#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace scrapbook {

// What the user wrote in config.toml. The app never changes that file; what it says wins over
// the settings page. Whatever is wrong in it is left out and explained, and the rest still counts.
struct Config {
    QHash<QString, int> choices; // by the name in settings.ini: the index in that setting's enum
    QString font;                // an installed family, or "" for one of the app's own
    int size = 0;                // pixels; 0 when not given, like the next two
    int lineHeight = 0;
    int width = 0;
    QVariantMap light, dark; // colour name: "#rrggbb"
    QVariantMap keys;        // every action: its keys, which may be none
    QStringList problems;
    bool broken = false; // not TOML at all, so nothing of it could be used
};

// Whether keys, their names and scrolling are those of a Mac. In dev builds SCRAPBOOK_AS=mac, or
// anything else, says so instead.
bool likeMac();
// "Ctrl+K" as people know it here: Qt's Ctrl is Cmd on a Mac, and its Meta is Ctrl.
QString shownKeys(const QString &keys);

Config readConfig(const QByteArray &text);

// The file as it is first made: everything that can be set, as comments.
QByteArray configTemplate();

}
