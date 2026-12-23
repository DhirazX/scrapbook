#pragma once

#include <QQuickImageProvider>

namespace scrapbook {

// The journal's paper as one solid tile, in either of two styles:
// "image://paper/drawn/fbf6ec/2f2a26/1.5" is drawn in that ink on that colour, for a screen
// with 1.5 device pixels to a unit; "image://paper/fibres/fbf6ec/0.13" is a realistic grain
// at that strength. Mixing them here, once, spares the GPU a see-through layer as large as
// the window in every frame.
class PaperImage : public QQuickImageProvider {
public:
    PaperImage() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

}
