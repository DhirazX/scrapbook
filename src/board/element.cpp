#include "board/element.h"

#include "board/picturestore.h"

#include <QJsonArray>
#include <QRandomGenerator>

#include <algorithm>
#include <array>
#include <cmath>

namespace scrapbook {
namespace {

constexpr double kMaxCoordinate = 1e7;
constexpr double kMinFont = 4;
constexpr double kMaxFont = 4000;
constexpr double kTiny = 1e-9;

const std::array<QString, 5> kTypes{QStringLiteral("stroke"), QStringLiteral("rect"),
                                    QStringLiteral("arrow"), QStringLiteral("text"),
                                    QStringLiteral("picture")};
const std::array<QString, Element::ColorCount> kColors{
    QStringLiteral("ink"), QStringLiteral("red"), QStringLiteral("orange"),
    QStringLiteral("green"), QStringLiteral("blue"), QStringLiteral("purple")};

double round2(double v)
{
    return std::round(v * 100) / 100 + 0.0; // + 0.0 turns -0 into 0
}

bool sane(double v)
{
    return std::isfinite(v) && std::abs(v) <= kMaxCoordinate;
}

bool sane(QPointF p)
{
    return sane(p.x()) && sane(p.y());
}

double length(QPointF p)
{
    return std::hypot(p.x(), p.y());
}

double cross(QPointF a, QPointF b)
{
    return a.x() * b.y() - a.y() * b.x();
}

double distance(QPointF p, QPointF a, QPointF b)
{
    const QPointF ab = b - a;
    const double squared = QPointF::dotProduct(ab, ab);
    const double t = squared > 0 ? std::clamp(QPointF::dotProduct(p - a, ab) / squared, 0.0, 1.0) : 0.0;
    return length(p - (a + ab * t));
}

double distance(QPointF a, QPointF b, QPointF c, QPointF d)
{
    const double c1 = cross(b - a, c - a), c2 = cross(b - a, d - a);
    const double c3 = cross(d - c, a - c), c4 = cross(d - c, b - c);
    if (((c1 > 0 && c2 < 0) || (c1 < 0 && c2 > 0)) && ((c3 > 0 && c4 < 0) || (c3 < 0 && c4 > 0)))
        return 0;
    return std::min({distance(a, c, d), distance(b, c, d), distance(c, a, b), distance(d, a, b)});
}

double distanceToOutline(QPointF a, QPointF b, const QRectF &r)
{
    return std::min({distance(a, b, r.topLeft(), r.topRight()), distance(a, b, r.topRight(), r.bottomRight()),
                     distance(a, b, r.bottomRight(), r.bottomLeft()), distance(a, b, r.bottomLeft(), r.topLeft())});
}

bool inside(QPointF p, const QRectF &r)
{
    return p.x() >= r.left() && p.x() <= r.right() && p.y() >= r.top() && p.y() <= r.bottom();
}

// QJsonValue readers that refuse the wrong kind; an absent value leaves `out` alone.
bool read(const QJsonObject &json, QLatin1String key, double *out)
{
    const QJsonValue v = json[key];
    if (v.isUndefined())
        return true;
    if (!v.isDouble() || !std::isfinite(v.toDouble()))
        return false;
    *out = v.toDouble();
    return true;
}

template <size_t N>
int indexOf(const std::array<QString, N> &names, const QString &name)
{
    const auto it = std::ranges::find(names, name);
    return it == names.end() ? -1 : int(it - names.begin());
}

}

// Shared with boarddocument.cpp, so that whatever a document holds can be read back
// from its file exactly.
namespace detail {

bool usable(const Element &e)
{
    if (e.type < Element::Stroke || e.type > Element::Picture || e.color < 0 || e.color >= Element::ColorCount
        || e.thickness < 0 || e.thickness > 2
        || !sane(e.pos) || !sane(e.size.width()) || !sane(e.size.height()))
        return false;
    switch (e.type) {
    case Element::Stroke:
        return !e.points.isEmpty() && std::ranges::all_of(e.points, [](QPointF p) { return sane(p); });
    case Element::Rect:
        return e.size.width() >= 0 && e.size.height() >= 0;
    case Element::Arrow:
        return true;
    case Element::Text:
        return e.size.width() >= 0 && e.size.height() >= 0
            && std::isfinite(e.fontSize) && e.fontSize >= 1 && e.fontSize <= kMaxFont;
    case Element::Picture:
        // Smaller would be rounded to nothing.
        return e.size.width() >= 0.01 && e.size.height() >= 0.01 && PictureStore::validName(e.picture);
    }
    return false;
}

// As the file will hold it: two decimals, and only what this type uses.
Element rounded(Element e)
{
    const auto roundPoint = [](QPointF p) { return QPointF(round2(p.x()), round2(p.y())); };
    e.pos = roundPoint(e.pos);
    e.size = e.type == Element::Stroke ? QSizeF() : QSizeF(round2(e.size.width()), round2(e.size.height()));
    if (e.type != Element::Stroke)
        e.points.clear();
    // Only detach shared points if one of them really changes.
    else if (!std::ranges::all_of(std::as_const(e.points), [&](QPointF p) {
                 const QPointF r = roundPoint(p);
                 return r.x() == p.x() && r.y() == p.y();
             }))
        std::ranges::transform(e.points, e.points.begin(), roundPoint);
    if (e.type != Element::Rect)
        e.filled = false;
    if (e.type == Element::Text) {
        e.fontSize = round2(e.fontSize);
    } else {
        e.text.clear();
        e.fontSize = Element().fontSize;
    }
    if (e.type == Element::Picture) { // has nothing drawn by hand
        e.color = Element().color;
        e.thickness = Element().thickness;
        e.seed = 0;
    } else {
        e.picture.clear();
    }
    return e;
}

}

QRectF Element::bounds() const
{
    if (type == Stroke) {
        if (points.isEmpty())
            return {pos, QSizeF(0, 0)};
        QPointF low = points.first(), high = low;
        for (const QPointF p : points) {
            low = {std::min(low.x(), p.x()), std::min(low.y(), p.y())};
            high = {std::max(high.x(), p.x()), std::max(high.y(), p.y())};
        }
        return {pos + low, pos + high};
    }
    return QRectF(pos, size).normalized();
}

double Element::strokeWidth() const
{
    return thickness <= 0 ? 2 : thickness == 1 ? 4 : 8;
}

bool Element::hit(QPointF point, double tolerance) const
{
    return hitBySegment(point, point, tolerance);
}

bool Element::hitBySegment(QPointF a, QPointF b, double tolerance) const
{
    const double reach = tolerance + (type == Text || type == Picture ? 0 : strokeWidth() / 2);
    const QRectF box = bounds();
    // Cheap rejection first: the eraser asks this of every element.
    if (std::max(a.x(), b.x()) < box.left() - reach || std::min(a.x(), b.x()) > box.right() + reach
        || std::max(a.y(), b.y()) < box.top() - reach || std::min(a.y(), b.y()) > box.bottom() + reach)
        return false;

    switch (type) {
    case Stroke: {
        if (points.isEmpty())
            return false;
        if (points.size() == 1)
            return distance(pos + points.first(), a, b) <= reach;
        for (qsizetype i = 1; i < points.size(); ++i) {
            if (distance(a, b, pos + points[i - 1], pos + points[i]) <= reach)
                return true;
        }
        return false;
    }
    case Arrow:
        return distance(a, b, pos, pos + QPointF(size.width(), size.height())) <= reach;
    case Rect:
        if (filled && (inside(a, box) || inside(b, box)))
            return true;
        return distanceToOutline(a, b, box) <= reach;
    case Text:
    case Picture:
        return inside(a, box) || inside(b, box) || distanceToOutline(a, b, box) <= reach;
    }
    return false;
}

Element Element::mapped(const QRectF &from, const QRectF &to) const
{
    // A flat box, such as a horizontal line's, has no scale in that direction.
    const bool wide = std::abs(from.width()) > kTiny;
    const bool tall = std::abs(from.height()) > kTiny;
    const double sx = wide ? to.width() / from.width() : 1;
    const double sy = tall ? to.height() / from.height() : 1;
    const auto map = [&](QPointF p) {
        return QPointF(to.x() + (p.x() - from.x()) * sx, to.y() + (p.y() - from.y()) * sy);
    };

    Element e = *this;
    e.pos = map(pos);
    switch (type) {
    case Stroke:
        if (sx != 1 || sy != 1) {
            for (QPointF &p : e.points)
                p = {p.x() * sx, p.y() * sy};
        }
        break;
    case Arrow:
        e.size = {size.width() * sx, size.height() * sy};
        break;
    case Rect:
    case Text:
    case Picture: {
        const QRectF box = QRectF(e.pos, QSizeF(size.width() * sx, size.height() * sy)).normalized();
        e.pos = box.topLeft();
        e.size = box.size();
        if (type == Text) {
            // Evenly, by whichever direction leaves it inside its share of the box.
            const double wanted = std::min(wide ? std::abs(sx) : std::abs(sy), tall ? std::abs(sy) : std::abs(sx));
            e.fontSize = wanted == 1 ? fontSize : std::clamp(fontSize * wanted, kMinFont, kMaxFont);
            const double scale = fontSize > 0 ? e.fontSize / fontSize : 1;
            e.size = size * scale;
        }
        break;
    }
    }
    return detail::usable(e) ? e : *this;
}

QJsonObject Element::toJson() const
{
    const Element e = detail::rounded(*this);
    QJsonObject json{
        {QLatin1String("id"), e.id},
        {QLatin1String("type"), kTypes[size_t(e.type)]},
        {QLatin1String("x"), e.pos.x()},
        {QLatin1String("y"), e.pos.y()},
    };
    if (e.type != Picture) {
        json[QLatin1String("color")] = kColors[size_t(e.color)];
        json[QLatin1String("thickness")] = e.thickness;
        json[QLatin1String("seed")] = qint64(e.seed);
    }
    if (e.type == Stroke) {
        QJsonArray flat; // x, y, x, y, ...
        for (const QPointF p : e.points) {
            flat.append(p.x());
            flat.append(p.y());
        }
        json[QLatin1String("points")] = flat;
    } else {
        json[QLatin1String("w")] = e.size.width();
        json[QLatin1String("h")] = e.size.height();
    }
    if (e.type == Rect)
        json[QLatin1String("filled")] = e.filled;
    if (e.type == Text) {
        json[QLatin1String("text")] = e.text;
        json[QLatin1String("fontSize")] = e.fontSize;
    }
    if (e.type == Picture)
        json[QLatin1String("picture")] = e.picture;
    return json;
}

std::optional<Element> Element::fromJson(const QJsonObject &json)
{
    Element e;
    const QJsonValue id = json[QLatin1String("id")];
    if (!id.isString() || id.toString().isEmpty())
        return std::nullopt;
    e.id = id.toString();

    const int typeIndex = indexOf(kTypes, json[QLatin1String("type")].toString());
    const int colorIndex = indexOf(kColors, json[QLatin1String("color")].toString(kColors[0]));
    if (typeIndex < 0 || colorIndex < 0)
        return std::nullopt;
    e.type = Type(typeIndex);
    e.color = Color(colorIndex);

    double x = 0, y = 0, w = 0, h = 0, thickness = e.thickness, seed = 0;
    if (!json.contains(QLatin1String("x")) || !json.contains(QLatin1String("y"))
        || !read(json, QLatin1String("x"), &x) || !read(json, QLatin1String("y"), &y)
        || !read(json, QLatin1String("w"), &w) || !read(json, QLatin1String("h"), &h)
        || !read(json, QLatin1String("thickness"), &thickness) || !read(json, QLatin1String("seed"), &seed)
        || !read(json, QLatin1String("fontSize"), &e.fontSize))
        return std::nullopt;
    if ((thickness != 0 && thickness != 1 && thickness != 2)
        || seed < 0 || seed > double(std::numeric_limits<quint32>::max()) || seed != std::floor(seed))
        return std::nullopt;
    e.pos = {x, y};
    if (e.type != Stroke)
        e.size = {w, h};
    e.thickness = int(thickness);
    e.seed = quint32(seed);

    const QJsonValue filled = json[QLatin1String("filled")];
    if (!filled.isUndefined() && !filled.isBool())
        return std::nullopt;
    e.filled = filled.toBool();

    const QJsonValue text = json[QLatin1String("text")];
    if (e.type == Text ? !text.isString() : !text.isUndefined())
        return std::nullopt;
    e.text = text.toString();

    const QJsonValue picture = json[QLatin1String("picture")];
    if (e.type == Picture ? !picture.isString() : !picture.isUndefined())
        return std::nullopt;
    e.picture = picture.toString();

    if (e.type == Stroke) {
        const QJsonValue points = json[QLatin1String("points")];
        const QJsonArray flat = points.toArray();
        if (!points.isArray() || flat.isEmpty() || flat.size() % 2 != 0)
            return std::nullopt;
        e.points.reserve(flat.size() / 2);
        for (qsizetype i = 0; i < flat.size(); i += 2) {
            if (!flat[i].isDouble() || !flat[i + 1].isDouble())
                return std::nullopt;
            e.points.append({flat[i].toDouble(), flat[i + 1].toDouble()});
        }
    }
    if (!detail::usable(e))
        return std::nullopt;
    return detail::rounded(std::move(e));
}

QString newElementId()
{
    // 60 random bits, short enough to keep files readable.
    return QString::number(QRandomGenerator::global()->generate64() >> 4, 36);
}

quint32 newSeed()
{
    return QRandomGenerator::global()->generate();
}

}
