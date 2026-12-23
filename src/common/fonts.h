#pragma once
#include "common/settings.h"

#include <QString>

namespace scrapbook {

// Loads a bundled font the first time it is asked for, since reading them all would slow
// every launch, and returns its family name. The interface uses Handwriting, whatever the
// writing is in; that is also the answer if another font cannot be loaded.
QString fontFamily(Settings::WritingFont font);

// The same, with only the regular face loaded: enough for a sample, and much quicker.
QString previewFamily(Settings::WritingFont font);

}
