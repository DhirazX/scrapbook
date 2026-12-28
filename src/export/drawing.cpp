#include "export/drawing.h"

#include "board/boardtext.h"
#include "board/picturecache.h"
#include "board/picturestore.h"
#include "board/shapes.h"

#include <QBuffer>
#include <QFile>
#include <QGlyphRun>
#include <QMimeDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QTextBlock>
#include <QTextLayout>

#include <algorithm>

namespace scrapbook {
namespace {

QColor lineColor(const Element &e, const DrawingLook &look)
{
    return e.color < look.palette.size() ? look.palette[e.color] : QColor(0x2f, 0x2a, 0x26);
}

QColor fillColor(const Element &e, const DrawingLook &look)
{
    QColor c = lineColor(e, look);
    c.setAlphaF(c.alphaF() * 0.2f); // as on the board
    return c;
}

// The lines of an element, relative to its place.
std::vector<Path> curves(const Element &e, double scale)
{
    std::vector<Path> out;
    for (const Path &path : outline(e)) {
        Path p = simplified(flatten(path, scale), 0.08 / scale);
        if (p.empty())
            continue;
        if (p.size() == 1) // a dot
            p.push_back(p[0] + QPointF(0.01, 0));
        out.push_back(std::move(p));
    }
    return out;
}

// Letters as shapes, relative to the element: the same wherever they are opened.
QPainterPath lettersOf(const Element &e, const QString &family)
{
    QTextDocument doc;
    layOut(doc, e.text, family);
    doc.size(); // lays it out
    QPainterPath letters;
    letters.setFillRule(Qt::WindingFill);
    for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
        const QPointF at = block.layout()->position();
        for (int l = 0; l < block.layout()->lineCount(); ++l) { // asked as a whole, the layout has none
            for (const QGlyphRun &run : block.layout()->lineAt(l).glyphRuns()) {
                const QList<quint32> glyphs = run.glyphIndexes();
                const QList<QPointF> places = run.positions();
                for (qsizetype i = 0; i < glyphs.size(); ++i)
                    letters.addPath(run.rawFont().pathForGlyph(glyphs[i]).translated(at + places[i]));
            }
        }
    }
    const double by = e.fontSize / kTextBase;
    return QTransform::fromScale(by, by).map(letters);
}

QString number(double v)
{
    QString s = QString::number(v, 'f', 2);
    while (s.endsWith(u'0'))
        s.chop(1);
    if (s.endsWith(u'.'))
        s.chop(1);
    return s == u"-0" ? QStringLiteral("0") : s;
}
QString point(QPointF p) { return number(p.x()) + u' ' + number(p.y()); }

QString colour(const char *what, const QColor &c)
{
    QString s = QStringLiteral(" %1=\"%2\"").arg(QLatin1String(what), c.name());
    if (c.alpha() < 255)
        s += QStringLiteral(" %1-opacity=\"%2\"").arg(QLatin1String(what), number(c.alphaF()));
    return s;
}

QString shapeData(const QPainterPath &path)
{
    QString d;
    for (int i = 0; i < path.elementCount(); ++i) {
        const auto at = path.elementAt(i);
        if (at.type == QPainterPath::MoveToElement)
            d += u'M' + point(at);
        else if (at.type == QPainterPath::LineToElement)
            d += u'L' + point(at);
        else if (at.type == QPainterPath::CurveToElement && i + 2 < path.elementCount()) {
            d += u'C' + point(at) + u' ' + point(path.elementAt(i + 1)) + u' ' + point(path.elementAt(i + 2));
            i += 2;
        }
    }
    return d;
}

QString picturePath(const Element &e, const DrawingLook &look)
{
    return PictureStore(look.pictureFolder).pathOf(e.picture);
}

}

QRectF drawingBounds(const QList<Element> &elements)
{
    QRectF all;
    for (const Element &e : elements) {
        QRectF box = e.bounds();
        if (e.type != Element::Text && e.type != Element::Picture) {
            // An arrow's head stands out to its sides.
            const double out = e.strokeWidth() / 2 + 4 + (e.type == Element::Arrow ? 12 + e.strokeWidth() : 0);
            box.adjust(-out, -out, out, out);
        }
        // Never empty, or QRectF would leave it out.
        all = all.united(box.adjusted(-0.5, -0.5, 0.5, 0.5));
    }
    return all;
}

void paintDrawing(QPainter &painter, const QList<Element> &elements, const DrawingLook &look, double scale)
{
    painter.save();
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    for (const Element &e : elements) {
        painter.save();
        painter.translate(e.pos);
        if (e.type == Element::Text) {
            painter.fillPath(lettersOf(e, look.family), lineColor(e, look));
        } else if (e.type == Element::Picture) {
            const QImage image = PictureCache::readNow(picturePath(e, look), e.size * scale);
            if (!image.isNull())
                painter.drawImage(QRectF({}, e.size), image);
        } else {
            if (e.type == Element::Rect && e.filled)
                painter.fillRect(QRectF({}, e.size), fillColor(e, look));
            painter.setPen(QPen(lineColor(e, look), e.strokeWidth(), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (const Path &path : curves(e, scale))
                painter.drawPolyline(path.data(), int(path.size()));
        }
        painter.restore();
    }
    painter.restore();
}

QByteArray svgOf(const QList<Element> &elements, const DrawingLook &look, const QColor &paper, double margin,
                 const QString &title)
{
    const QRectF box = drawingBounds(elements).adjusted(-margin, -margin, margin, margin);
    const QString size = QStringLiteral("width=\"%1\" height=\"%2\"").arg(number(box.width()), number(box.height()));
    QString out = QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
                                 "%1 viewBox=\"%2 %3\">\n")
                      .arg(size, point(box.topLeft()), number(box.width()) + u' ' + number(box.height()));
    out += u"<title>" + title.toHtmlEscaped() + u"</title>\n";
    if (paper.isValid())
        out += QStringLiteral("<rect x=\"%1\" y=\"%2\" ").arg(number(box.x()), number(box.y())) + size + colour("fill", paper) + u"/>\n";
    int pictures = 0;
    for (const Element &e : elements) {
        const QString place = QStringLiteral(" transform=\"translate(%1)\"").arg(point(e.pos));
        const QString extent = QStringLiteral(" width=\"%1\" height=\"%2\"").arg(number(e.size.width()), number(e.size.height()));
        if (e.type == Element::Text) {
            out += u"<path" + place + colour("fill", lineColor(e, look)) + u" d=\"" + shapeData(lettersOf(e, look.family)) + u"\"/>\n";
        } else if (e.type == Element::Picture) {
            const QString path = picturePath(e, look);
            // Read once, small: only to know whether it can be shown and has corners to round.
            const QImage image = PictureCache::readNow(path, {64, 64});
            QFile file(path);
            if (image.isNull() || !file.open(QIODevice::ReadOnly))
                continue;
            const QByteArray data = file.readAll();
            const QString id = QStringLiteral("corners%1").arg(++pictures);
            const double radius = std::min(e.size.width(), e.size.height()) * PictureCache::Rounding;
            out += QStringLiteral("<clipPath id=\"%1\"><rect%2 rx=\"%3\"/></clipPath>\n").arg(id, extent, number(radius));
            out += u"<g" + place + u"><image" + extent + u" preserveAspectRatio=\"none\" clip-path=\"url(#" + id
                + u")\" xlink:href=\"data:" + QMimeDatabase().mimeTypeForFileNameAndData(path, data).name() + u";base64,"
                + QLatin1String(data.toBase64()) + u"\"/></g>\n";
        } else {
            out += u"<g" + place + u">";
            if (e.type == Element::Rect && e.filled)
                out += u"<rect" + extent + colour("fill", fillColor(e, look)) + u"/>";
            QString d;
            for (const Path &path : curves(e, 4)) { // sharp up to four times its size
                for (size_t i = 0; i < path.size(); ++i)
                    d += (i ? u'L' : u'M') + point(path[i]);
            }
            out += u"<path fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\" stroke-width=\"" + number(e.strokeWidth())
                + u"\"" + colour("stroke", lineColor(e, look)) + u" d=\"" + d + u"\"/></g>\n";
        }
    }
    return (out + u"</svg>\n").toUtf8();
}

}
