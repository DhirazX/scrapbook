#pragma once
#include <QString>

namespace scrapbook {
// Loads the bundled handwriting font and returns its family name,
// or an empty string if it could not be loaded.
QString loadHandwritingFont();
}
