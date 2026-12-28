#pragma once
#include "board/element.h"

#include <QColor>

class QPainter;

// A drawing outside the app: painted on anything Qt can paint on, or as SVG.
// Safe on any thread.
namespace scrapbook {

struct DrawingLook {
    QList<QColor> palette; // in the order of Element::Color
    QString family;        // of its texts
    QString pictureFolder;
};

// Everything that is painted, with the width of lines and their wobble.
QRectF drawingBounds(const QList<Element> &elements);

// In board units. `scale` is how many device pixels one of them will be.
void paintDrawing(QPainter &painter, const QList<Element> &elements, const DrawingLook &look, double scale);

// Complete in itself: letters are outlines and pictures are inside. No paper if it is invalid.
QByteArray svgOf(const QList<Element> &elements, const DrawingLook &look, const QColor &paper, double margin,
                 const QString &title);

}
