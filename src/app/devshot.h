#pragma once
class QQuickWindow;

namespace scrapbook {
// Dev builds only. SCRAPBOOK_SHOT=file.png saves a picture of the window and quits.
// SCRAPBOOK_KEYS="Ctrl+D" or "Ctrl+F,t,e,a" presses keys first.
void setUpDevShot(QQuickWindow *window);
}
