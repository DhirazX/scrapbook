#pragma once

class QQuickWindow;

namespace scrapbook::timing {
// Startup timing, printed to stderr when SCRAPBOOK_TIMING=1.
// Times count from when the kernel created the process (10 ms resolution).
void mark(const char *label);
// Marks the first frame handed to the compositor. With SCRAPBOOK_TIMING=exit
// the app also quits then, so launches can be measured in a loop.
void watchFirstFrame(QQuickWindow *window);
}
