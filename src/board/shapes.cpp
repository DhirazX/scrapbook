#include "board/shapes.h"

#include <QColor>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace scrapbook {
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
    std::vector<Mesh> &meshes;
    double inner, outer, radiusPx;
    QSGGeometry::ColoredPoint2D solid{}, clear{};

    Mesh &mesh() { return meshes.back(); }
    // Indices are 16 bit, so start another mesh when `more` vertices would not fit.
    void reserve(size_t more)
    {
        if (meshes.empty() || mesh().vertices.size() + more > 65535)
            meshes.emplace_back();
    }
    quint16 add(QPointF p, bool opaque)
    {
        auto v = opaque ? solid : clear;
        v.x = float(p.x());
        v.y = float(p.y());
        mesh().vertices.push_back(v);
        return quint16(mesh().vertices.size() - 1);
    }
    void tri(int a, int b, int c)
    {
        for (int i : {a, b, c})
            mesh().indices.push_back(quint16(i));
    }
    void quad(int a, int b, int c, int d) { tri(a, b, c); tri(b, d, c); }

    // Half disc at p facing direction d.
    void cap(QPointF p, QPointF d)
    {
        const int n = std::clamp(int(std::ceil(std::sqrt(radiusPx) * 3)), 3, 24);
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
    // Rows needed to round the outside of a bend without visible corners.
    int rowsAt(QPointF before, QPointF after) const
    {
        const double turn = std::acos(std::clamp(dot(before, after), -1.0, 1.0));
        const double step = 2 * std::acos(std::max(0.0, 1 - 0.12 / radiusPx));
        return 1 + std::min(int(turn / step), 16);
    }
    void ribbon(const QPointF *p, int count)
    {
        int prev = -1;
        const auto row = [&](QPointF at, QPointF left, QPointF right) {
            const int now = add(at + left * outer, false);
            add(at + left * inner, true);
            add(at + right * inner, true);
            add(at + right * outer, false);
            if (prev >= 0)
                for (int k = 0; k < 3; ++k)
                    quad(prev + k, prev + k + 1, now + k, now + k + 1);
            prev = now;
        };
        for (int i = 0; i < count; ++i) {
            const QPointF before = unit(p[i] - p[std::max(i - 1, 0)]);
            const QPointF after = unit(p[std::min(i + 1, count - 1)] - p[i]);
            if (i == 0 || i == count - 1) {
                const QPointF n = normal(i == 0 ? after : before);
                row(p[i], n, -n);
                continue;
            }
            QPointF n = normal(unit(before + after));
            n /= std::max(0.6, dot(n, normal(before)));
            const int rows = rowsAt(before, after);
            if (rows == 1) {
                row(p[i], n, -n);
                continue;
            }
            // The outside follows an arc while the inside stays on one point.
            const bool leftTurn = dot(normal(before), after) > 0;
            const QPointF a = leftTurn ? -normal(before) : normal(before);
            const QPointF b = leftTurn ? -normal(after) : normal(after);
            const double turn = std::acos(std::clamp(dot(a, b), -1.0, 1.0));
            for (int k = 0; k < rows; ++k) {
                const double t = double(k) / (rows - 1);
                const QPointF arc = (a * std::sin((1 - t) * turn) + b * std::sin(t * turn)) / std::sin(turn);
                leftTurn ? row(p[i], n, arc) : row(p[i], arc, -n);
            }
        }
        cap(p[0], unit(p[0] - p[1]));
        cap(p[count - 1], unit(p[count - 1] - p[count - 2]));
    }
};

double range(QRandomGenerator &r, double lo, double hi) { return lo + r.generateDouble() * (hi - lo); }

// Two passes of a slightly bowed line. `loose` is how far the ends may stray.
void sketchyLine(std::vector<Path> &out, QPointF a, QPointF b, QRandomGenerator &r, double looseA, double looseB)
{
    const double len = length(b - a);
    const QPointF side = normal(unit(b - a));
    const auto jitter = [&](double amount) {
        amount = std::min(amount, len * 0.03);
        const double x = range(r, -amount, amount); // drawn in a fixed order
        const double y = range(r, -amount, amount);
        return QPointF(x, y);
    };
    for (int pass = 0; pass < 2; ++pass) {
        const double bow = range(r, -1, 1) * std::min(len * 0.012, 6.0);
        const double at = range(r, 0.35, 0.65);
        const QPointF from = a + jitter(looseA);
        const QPointF mid = a + (b - a) * at + side * bow + jitter(looseA / 2);
        out.push_back({from, mid, b + jitter(looseB)});
    }
}

constexpr size_t kLongestRun = 12000; // rows in one ribbon, 4 vertices each

}

// Ramer-Douglas-Peucker, iterative.
Path simplified(const Path &path, double tolerance)
{
    if (path.size() < 3)
        return path;
    std::vector<char> keep(path.size(), 0);
    keep.front() = keep.back() = 1;
    // In runs of limited length, or a long zigzag would take quadratic time.
    constexpr size_t run = 512;
    std::vector<std::pair<size_t, size_t>> stack;
    for (size_t from = 0; from + 1 < path.size(); from += run) {
        const size_t to = std::min(from + run, path.size() - 1);
        keep[from] = keep[to] = 1;
        stack.emplace_back(from, to);
    }
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        const QPointF ab = path[b] - path[a];
        const double len2 = dot(ab, ab);
        double worst = 0;
        size_t at = a;
        for (size_t i = a + 1; i < b; ++i) {
            const QPointF ap = path[i] - path[a];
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
    for (size_t i = 0; i < path.size(); ++i)
        if (keep[i])
            out.push_back(path[i]);
    return out;
}

std::vector<Path> outline(const Element &e)
{
    std::vector<Path> out;
    QRandomGenerator r(e.seed);
    // Thicker lines need more play for the two passes to show.
    const double loose = 1.6 + e.strokeWidth() * 0.45;
    if (e.type == Element::Stroke) {
        out.emplace_back(e.points.cbegin(), e.points.cend());
    } else if (e.type == Element::Rect) {
        const double w = e.size.width(), h = e.size.height();
        const QPointF corners[] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
        for (int i = 0; i < 4; ++i)
            sketchyLine(out, corners[i], corners[(i + 1) % 4], r, loose, loose);
    } else if (e.type == Element::Arrow) {
        const QPointF tip(e.size.width(), e.size.height());
        const double len = length(tip);
        sketchyLine(out, {0, 0}, tip, r, loose, 0.8);
        const double head = std::min(12 + e.strokeWidth() * 3, len * 0.45);
        const QPointF back = -unit(tip), side = normal(back);
        for (const double turn : {0.42, -0.42})
            sketchyLine(out, tip, tip + (back * std::cos(turn) + side * std::sin(turn)) * head, r, 0.6, 1.6);
    }
    return out;
}

std::vector<Mesh> tessellate(const Element &element, const QColor &line, const QColor &fill, double scale)
{
    std::vector<Mesh> meshes;
    const double widthPx = element.strokeWidth() * scale;
    const double half = std::max(widthPx, 1.0) / 2;
    Builder b{meshes, (half - 0.5) / scale, (half + 0.5) / scale, half};
    const auto premultiplied = [&](const QColor &c, double alpha) {
        QSGGeometry::ColoredPoint2D v{};
        const auto channel = [&](int value) { return uchar(std::lround(value * alpha)); };
        v.set(0, 0, channel(c.red()), channel(c.green()), channel(c.blue()), channel(255));
        return v;
    };

    if (element.type == Element::Rect && element.filled && fill.alpha() > 0) {
        b.solid = premultiplied(fill, fill.alphaF());
        const double w = element.size.width(), h = element.size.height();
        const double soft = 0.5 / scale;
        b.reserve(8);
        const QPointF corners[] = {{0, 0}, {w, 0}, {0, h}, {w, h}};
        int in[4], outer[4];
        for (int i = 0; i < 4; ++i) {
            const QPointF away((i & 1) ? soft : -soft, (i & 2) ? soft : -soft);
            in[i] = b.add(corners[i] - away, true);
            outer[i] = b.add(corners[i] + away, false);
        }
        b.quad(in[0], in[1], in[2], in[3]);
        for (const auto &[p, q] : {std::pair{0, 1}, {1, 3}, {3, 2}, {2, 0}})
            b.quad(in[p], outer[p], in[q], outer[q]);
    }

    // Lines thinner than a pixel stay one pixel wide and fade instead.
    b.solid = premultiplied(line, std::min(widthPx, 1.0) * line.alphaF());
    for (const Path &path : outline(element)) {
        // Drop samples that do not matter at this size; wide lines need finer turns.
        Path p = simplified(flatten(path, scale), 0.15 / (1 + half / 10) / scale);
        if (p.empty())
            continue;
        if (p.size() == 1)
            p.push_back(p[0] + QPointF(0.01, 0));
        // Break at sharp turns; the two caps then form a round join.
        size_t start = 0, rows = 2;
        for (size_t i = 1; i < p.size(); ++i) {
            const bool end = i + 1 == p.size();
            const QPointF before = unit(p[i] - p[i - 1]);
            const QPointF after = end ? before : unit(p[i + 1] - p[i]);
            if (end || rows >= kLongestRun || dot(before, after) < 0.5) {
                b.reserve(rows * 4 + 120);
                b.ribbon(&p[start], int(i - start + 1));
                start = i;
                rows = 2;
            } else {
                rows += size_t(b.rowsAt(before, after));
            }
        }
    }
    return meshes;
}

}
