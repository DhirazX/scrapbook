#pragma once
#include "board/element.h"

#include <QColor>
#include <QSGGeometry>

#include <vector>

namespace scrapbook {

using Path = std::vector<QPointF>;

// The sketchy lines of an element (not Text), the same every time for the same
// element. In coordinates relative to element.pos.
std::vector<Path> outline(const Element &element);

struct Mesh {
    std::vector<QSGGeometry::ColoredPoint2D> vertices;
    std::vector<quint16> indices;
};
// Smooth-edged triangles for `scale` device pixels per board unit. Split into
// several meshes when one would pass 65,535 vertices.
std::vector<Mesh> tessellate(const Element &element, const QColor &line, const QColor &fill, double scale);

// A smooth curve through the points, fine enough for `scale` device pixels per unit.
Path flatten(const Path &source, double scale);
// Fewer points for the same line, within `tolerance`.
Path simplified(const Path &path, double tolerance);

}
