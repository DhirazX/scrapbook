#pragma once

#include <QQuickImageProvider>

namespace scrapbook {

// The journal's paper as one solid tile: "image://paper/fbf6ec/0.13" is the grain at that
// strength over that colour. Mixing it here, once, spares the GPU a see-through layer as
// large as the window in every frame.
class PaperImage : public QQuickImageProvider {
public:
    PaperImage() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

}
