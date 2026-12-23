#include "app/paperimage.h"

#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>

#include <cmath>
#include <numbers>

namespace scrapbook {
namespace {

constexpr double kTau = 2 * std::numbers::pi;

QImage fibres(const QColor &paper, double strength)
{
    const QImage grain(QStringLiteral(":/assets/paper/grain.png"));
    QImage tile(grain.size(), QImage::Format_RGB32); // no alpha, so it is drawn without blending
    if (!tile.isNull()) {
        tile.fill(paper);
        QPainter painter(&tile);
        painter.setOpacity(strength);
        painter.drawImage(0, 0, grain);
    }
    return tile;
}

// Paper as an illustrator would hint at it: short soft pencil flecks and dots, and nothing
// long or curled, which looks like hair on the page. The seed is fixed, so it is always the same.
class Drawn
{
public:
    Drawn(const QColor &paper, const QColor &ink, double ratio)
        : m_ink(ink), m_dark(paper.lightnessF() < 0.5), m_image((kSize * ratio).toSize(), QImage::Format_RGB32)
    {
        m_image.fill(paper);
        m_painter.begin(&m_image);
        m_painter.setRenderHint(QPainter::Antialiasing);
        m_painter.scale(m_image.width() / kSize.width(), m_image.height() / kSize.height());
    }

    QImage draw()
    {
        everywhere(19, 15, [&](QPointF at) { fleck(at); });
        everywhere(30, 23, [&](QPointF at) { dot(at); });
        m_painter.end();
        return m_image;
    }

private:
    static constexpr QSizeF kSize{1400, 1100};

    double between(double least, double most) { return least + (most - least) * m_random.generateDouble(); }
    QColor ink(double opacity) const { QColor c = m_ink; c.setAlphaF(float(m_dark ? opacity * 0.8 : opacity)); return c; }

    // Once in each cell of a grid: scattered, but with no crowds and no bare patches.
    template<typename Draw> void everywhere(int columns, int rows, Draw draw)
    {
        for (int i = 0; i < columns * rows; ++i)
            draw(QPointF((i % columns + between(0.05, 0.95)) * kSize.width() / columns,
                         (i / columns + between(0.05, 0.95)) * kSize.height() / rows));
    }
    // What sticks out on one side comes back in on the other, so the tile has no seams.
    void put(const QPainterPath &path, const QPen &pen, const QBrush &brush = Qt::NoBrush)
    {
        m_painter.setPen(pen);
        m_painter.setBrush(brush);
        const QRectF all(QPointF(), kSize);
        for (const double dx : {-kSize.width(), 0.0, kSize.width()}) {
            for (const double dy : {-kSize.height(), 0.0, kSize.height()}) {
                if (path.boundingRect().adjusted(-3, -3, 3, 3).translated(dx, dy).intersects(all))
                    m_painter.drawPath(path.translated(dx, dy));
            }
        }
    }
    QPen pencil(double width, double opacity) const { return {ink(opacity), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin}; }

    QPainterPath stroke(QPointF at, double angle, double length, double bend)
    {
        const QPointF along(std::cos(angle), std::sin(angle)), across(-along.y(), along.x());
        QPainterPath path(at - along * length / 2);
        path.quadTo(at + across * bend, at + along * length / 2);
        return path;
    }
    void fleck(QPointF at) // short and wide, almost straight
    {
        const double length = between(3, 7.5);
        put(stroke(at, between(0, kTau), length, length * between(-0.12, 0.12)), pencil(between(1.6, 2.4), between(0.055, 0.1)));
    }
    void dot(QPointF at)
    {
        QPainterPath path;
        const double r = between(0.8, 1.7);
        path.addEllipse(at, r, r * between(0.7, 1));
        put(path, Qt::NoPen, ink(between(0.09, 0.16)));
    }

    QColor m_ink;
    bool m_dark;
    QImage m_image;
    QPainter m_painter;
    QRandomGenerator m_random{1923};
};

}

QImage PaperImage::requestImage(const QString &id, QSize *size, const QSize &)
{
    const QStringList parts = id.split(u'/');
    const auto colour = [&](int i) { return QColor(u'#' + parts.value(i)); };
    const QImage tile = parts.first() == u"drawn" ? Drawn(colour(1), colour(2), std::clamp(parts.value(3).toDouble(), 0.5, 4.0)).draw()
                                                  : fibres(colour(1), parts.value(2).toDouble());
    if (size)
        *size = tile.size();
    return tile;
}

}
