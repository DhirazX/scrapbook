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

// Handmade paper as an illustrator would hint at it: a few long loose threads, and between
// them curled fibres, flecks and dots. The seed is fixed, so it is always the same.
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
        everywhere(7, 5, [&](QPointF at) { thread(at); });
        everywhere(12, 9, [&](QPointF at) { fibre(at); });
        everywhere(20, 15, [&](QPointF at) { fleck(at); });
        everywhere(26, 20, [&](QPointF at) { dot(at); });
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
    void thread(QPointF at) // wanders, now and then with a loop
    {
        double angle = between(0, kTau), turn = between(-0.5, 0.5);
        QPainterPath path(at);
        QPointF from = at;
        const int steps = 5 + m_random.bounded(5);
        for (int i = 0; i < steps; ++i) {
            const double step = between(11, 19);
            const QPointF bend = from + QPointF(std::cos(angle), std::sin(angle)) * step;
            angle += turn;
            const QPointF to = bend + QPointF(std::cos(angle), std::sin(angle)) * step * 0.5;
            path.quadTo(bend, to);
            from = to;
            turn = std::clamp(turn + between(-0.75, 0.75), -1.3, 1.3);
        }
        put(path, pencil(1.4, 0.085));
    }
    void fibre(QPointF at) // a loose S, or a C where both halves bend the same way
    {
        const double angle = between(0, kTau), size = between(9, 20);
        const QPointF along(std::cos(angle) * size, std::sin(angle) * size), across(-along.y(), along.x());
        QPainterPath path(at - along);
        path.quadTo(at - along * 0.5 + across * between(0.25, 0.7), at);
        path.quadTo(at + along * 0.5 + across * between(-0.7, 0.5), at + along);
        put(path, pencil(between(1.1, 1.5), between(0.09, 0.14)));
    }
    void fleck(QPointF at) { put(stroke(at, between(0, kTau), between(4, 11), between(-2.5, 2.5)), pencil(between(1.1, 1.7), between(0.08, 0.14))); }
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
