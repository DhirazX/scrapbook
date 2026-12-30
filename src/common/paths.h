#pragma once
#include <QString>

namespace scrapbook {
// Default folder holding journal/, boards/ and .backups/: SCRAPBOOK_DATA if set,
// else ~/Scrapbook, or ~/Scrapbook-dev in dev builds. Never created here.
QString defaultRoot();
// <SCRAPBOOK_DATA>/settings.ini if set, else ~/.config/scrapbook[-dev]/settings.ini,
// or in %APPDATA%\\scrapbook[-dev] on Windows.
QString settingsFile();
// Separates running instances: real, dev, and each SCRAPBOOK_DATA.
QString instanceKey();
// True for builds that keep away from the real ~/Scrapbook.
bool isDevBuild();
}
