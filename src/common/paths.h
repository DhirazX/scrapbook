#pragma once
#include <QString>

namespace scrapbook {
// Folder holding journal/, boards/ and .backups/. Absolute, never created here.
// Order: SCRAPBOOK_DATA, then the "dataRoot" setting, then the default.
QString dataRoot();
// True for builds that keep away from the real ~/Scrapbook.
bool isDevBuild();
}
