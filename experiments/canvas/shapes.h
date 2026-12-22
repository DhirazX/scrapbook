#pragma once
#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QSGGeometry>

#include <vector>

using Path = std::vector<QPointF>;

struct Element {
    std::vector<Path> paths; // smooth curves through these world points
    QColor color;
    float width = 2;
    QRectF bounds;
    void updateBounds();
};

struct Mesh {
    std::vector<QSGGeometry::ColoredPoint2D> vertices;
    std::vector<quint16> indices;
};

Path simplified(const Path &points, double tolerance);
std::vector<Path> sketchyLine(QPointF a, QPointF b, quint32 seed);
std::vector<Element> generateElements(int count, QRectF *world);
// Turns an element into feathered triangles, detailed for `scale` px per unit.
Mesh tessellate(const Element &element, double scale);
