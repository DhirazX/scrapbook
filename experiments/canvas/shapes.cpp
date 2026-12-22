#include "shapes.h"

#include <QRandomGenerator>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace {
double length(QPointF p) { return std::hypot(p.x(), p.y()); }
double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
QPointF unit(QPointF p) { const double l = length(p); return l > 1e-9 ? p / l : QPointF(1, 0); }
QPointF normal(QPointF d) { return {-d.y(), d.x()}; }

// Catmull-Rom through the points, sampled so the error stays under ~0.2 px.
Path flatten(const Path &source, double scale)
{
    Path pts;
    for (size_t i = 0; i < source.size(); ++i) {
        const bool last = i + 1 == source.size();
        if (pts.empty() || length(source[i] - pts.back()) * scale > 0.8)
            pts.push_back(source[i]);
        else if (last && pts.size() > 1)
            pts.back() = source[i];
    }
    if (pts.size() < 3)
        return pts;
    Path out{pts.front()};
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const QPointF p0 = pts[i ? i - 1 : 0], p1 = pts[i], p2 = pts[i + 1];
        const QPointF p3 = pts[std::min(i + 2, pts.size() - 1)];
        const QPointF c1 = p1 + (p2 - p0) / 6, c2 = p2 - (p3 - p1) / 6;
        const double bend = std::max(length(p1 - 2 * c1 + c2), length(c1 - 2 * c2 + p2)) * 6 * scale;
        const int n = std::clamp(int(std::ceil(std::sqrt(bend / (8 * 0.2)))), 1, 24);
        for (int s = 1; s <= n; ++s) {
            const double t = double(s) / n, u = 1 - t;
            out.push_back(u * u * u * p1 + 3 * u * u * t * c1 + 3 * u * t * t * c2 + t * t * t * p2);
        }
    }
    return out;
}

struct Builder {
    Mesh &mesh;
    double inner, outer, radiusPx;
    QSGGeometry::ColoredPoint2D solid{}, clear{};

    quint16 add(QPointF p, bool opaque)
    {
        auto v = opaque ? solid : clear;
        v.x = float(p.x());
        v.y = float(p.y());
        mesh.vertices.push_back(v);
        return quint16(mesh.vertices.size() - 1);
    }
    void tri(int a, int b, int c)
    {
        for (int i : {a, b, c})
            mesh.indices.push_back(quint16(i));
    }
    void quad(int a, int b, int c, int d) { tri(a, b, c); tri(b, d, c); }

    // Half disc at p facing direction d.
    void cap(QPointF p, QPointF d)
    {
        const int n = std::clamp(int(std::ceil(std::sqrt(radiusPx) * 3)), 3, 16);
        const quint16 centre = add(p, true);
        int prevIn = 0, prevOut = 0;
        for (int i = 0; i <= n; ++i) {
            const double a = std::numbers::pi * (double(i) / n - 0.5);
            const QPointF dir = d * std::cos(a) + normal(d) * std::sin(a);
            const int in = add(p + dir * inner, true), out = add(p + dir * outer, false);
            if (i) {
                tri(centre, prevIn, in);
                quad(prevIn, prevOut, in, out);
            }
            prevIn = in;
            prevOut = out;
        }
    }
    void ribbon(const QPointF *p, int count)
    {
        int prev = -1;
        for (int i = 0; i < count; ++i) {
            const QPointF before = unit(p[i] - p[std::max(i - 1, 0)]);
            const QPointF after = unit(p[std::min(i + 1, count - 1)] - p[i]);
            QPointF n = normal(i == 0 ? after : i == count - 1 ? before : unit(before + after));
            if (i > 0 && i < count - 1)
                n /= std::max(0.6, dot(n, normal(before)));
            const int row = add(p[i] + n * outer, false);
            add(p[i] + n * inner, true);
            add(p[i] - n * inner, true);
            add(p[i] - n * outer, false);
            if (prev >= 0)
                for (int k = 0; k < 3; ++k)
                    quad(prev + k, prev + k + 1, row + k, row + k + 1);
            prev = row;
        }
        cap(p[0], unit(p[0] - p[1]));
        cap(p[count - 1], unit(p[count - 1] - p[count - 2]));
    }
};

double range(QRandomGenerator &r, double lo, double hi) { return lo + r.generateDouble() * (hi - lo); }

void append(std::vector<Path> &to, std::vector<Path> from)
{
    for (Path &p : from)
        to.push_back(std::move(p));
}
}

void Element::updateBounds()
{
    double l = 1e300, t = 1e300, r = -1e300, b = -1e300;
    for (const Path &path : paths)
        for (QPointF p : path) {
            l = std::min(l, p.x()); r = std::max(r, p.x());
            t = std::min(t, p.y()); b = std::max(b, p.y());
        }
    const double pad = width + 4;
    bounds = QRectF(QPointF(l, t), QPointF(r, b)).adjusted(-pad, -pad, pad, pad);
}

// Ramer-Douglas-Peucker, iterative.
Path simplified(const Path &points, double tolerance)
{
    if (points.size() < 3)
        return points;
    std::vector<char> keep(points.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<size_t, size_t>> stack{{0, points.size() - 1}};
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        const QPointF ab = points[b] - points[a];
        const double len2 = dot(ab, ab);
        double worst = 0;
        size_t at = a;
        for (size_t i = a + 1; i < b; ++i) {
            const QPointF ap = points[i] - points[a];
            const double t = len2 > 0 ? std::clamp(dot(ap, ab) / len2, 0.0, 1.0) : 0;
            const double d = length(ap - ab * t);
            if (d > worst) { worst = d; at = i; }
        }
        if (worst > tolerance) {
            keep[at] = 1;
            stack.push_back({a, at});
            stack.push_back({at, b});
        }
    }
    Path out;
    for (size_t i = 0; i < points.size(); ++i)
        if (keep[i])
            out.push_back(points[i]);
    return out;
}

std::vector<Path> sketchyLine(QPointF a, QPointF b, quint32 seed)
{
    QRandomGenerator r(seed);
    const double len = length(b - a), wobble = std::min(2.5, len * 0.03);
    const QPointF side = normal(unit(b - a));
    auto jitter = [&](double amount) { return QPointF(range(r, -amount, amount), range(r, -amount, amount)); };
    std::vector<Path> out;
    for (int pass = 0; pass < 2; ++pass) {
        const double bow = range(r, -1, 1) * len * 0.012;
        const double at = range(r, 0.35, 0.65);
        out.push_back({a + jitter(wobble), a + (b - a) * at + side * bow + jitter(wobble * 0.5),
                       b + jitter(wobble)});
    }
    return out;
}

std::vector<Element> generateElements(int count, QRectF *world)
{
    const QColor palette[] = {"#1e1e1e", "#1e1e1e", "#1e1e1e", "#e03131", "#1971c2", "#2f9e44", "#f08c00"};
    QRandomGenerator r(42);
    const int columns = int(std::ceil(std::sqrt(count * 1.6)));
    const double cell = 150;
    std::vector<Element> all;
    all.reserve(size_t(count));
    for (int i = 0; i < count; ++i) {
        const QPointF o((i % columns) * cell + range(r, 0, 40), (i / columns) * cell + range(r, 0, 40));
        Element e;
        e.color = palette[r.bounded(7)];
        e.width = float(std::array{2, 2, 4, 7}[size_t(r.bounded(4))]);
        const int kind = r.bounded(10);
        if (kind == 0) {
            const QRectF b(o, QSizeF(range(r, 60, 120), range(r, 40, 90)));
            const QPointF c[] = {b.topLeft(), b.topRight(), b.bottomRight(), b.bottomLeft()};
            for (int k = 0; k < 4; ++k)
                append(e.paths, sketchyLine(c[k], c[(k + 1) % 4], r.generate()));
            e.width = 2;
        } else if (kind == 1) {
            const QPointF b = o + QPointF(range(r, 50, 130), range(r, -40, 90));
            const QPointF d = unit(b - o), n = normal(d);
            append(e.paths, sketchyLine(o, b, r.generate()));
            append(e.paths, sketchyLine(b, b - d * 16 + n * 8, r.generate()));
            append(e.paths, sketchyLine(b, b - d * 16 - n * 8, r.generate()));
            e.width = 2;
        } else {
            // Loopy handwriting-like stroke, 60 recorded points.
            Path p;
            const double size = range(r, 8, 22), speed = range(r, 0.35, 0.6), phase = range(r, 0, 6);
            for (int k = 0; k < 60; ++k) {
                const double t = k * speed + phase;
                p.push_back(o + QPointF(k * 1.7 + std::cos(t) * size * 0.6,
                                        30 + std::sin(t) * size * (0.7 + 0.3 * std::sin(k * 0.21))));
            }
            e.paths.push_back(std::move(p));
        }
        e.updateBounds();
        all.push_back(std::move(e));
    }
    *world = QRectF(0, 0, columns * cell, std::ceil(double(count) / columns) * cell);
    return all;
}

Mesh tessellate(const Element &element, double scale)
{
    Mesh mesh;
    const double widthPx = element.width * scale;
    const double half = std::max(widthPx, 1.0) / 2;
    // Lines thinner than a pixel stay one pixel wide and fade instead.
    const double alpha = std::min(widthPx, 1.0) * element.color.alphaF();
    Builder b{mesh, (half - 0.5) / scale, (half + 0.5) / scale, half};
    auto channel = [&](int c) { return uchar(std::lround(c * alpha)); };
    b.solid.set(0, 0, channel(element.color.red()), channel(element.color.green()),
                channel(element.color.blue()), uchar(std::lround(255 * alpha)));
    b.clear.set(0, 0, 0, 0, 0, 0);

    for (const Path &path : element.paths) {
        // Drop samples that do not matter at this size; wide lines need finer turns.
        Path p = simplified(flatten(path, scale), 0.15 / (1 + half / 10) / scale);
        if (p.empty())
            continue;
        if (p.size() == 1)
            p.push_back(p[0] + QPointF(0.01, 0));
        // Break at sharp turns; the two caps then form a round join.
        size_t start = 0;
        for (size_t i = 1; i < p.size(); ++i) {
            const bool end = i + 1 == p.size();
            if (end || dot(unit(p[i] - p[i - 1]), unit(p[i + 1] - p[i])) < 0.5) {
                if (mesh.vertices.size() + (i - start + 1) * 4 + 80 > 65535)
                    return mesh; // 16-bit index limit; the real app must split instead
                b.ribbon(&p[start], int(i - start + 1));
                start = i;
            }
        }
    }
    return mesh;
}
