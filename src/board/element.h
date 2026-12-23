#pragma once
#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <optional>

namespace scrapbook {

// One thing drawn on a board. A plain value: copy, change, hand back to the document.
struct Element {
    enum Type { Stroke, Rect, Arrow, Text, Picture };
    // Stored by name, shown in a light or dark variant by the theme.
    enum Color { Ink, Red, Orange, Green, Blue, Purple };
    static constexpr int ColorCount = 6;

    QString id;
    Type type = Stroke;
    // Rect, Text and Picture: top left corner. Arrow: its tail. Stroke: origin of `points`.
    QPointF pos;
    // Rect and Picture: never negative. Arrow: from tail to tip, may be negative.
    // Text: measured when edited, so that bounds need no fonts.
    QSizeF size;
    QList<QPointF> points; // Stroke only, relative to pos
    Color color = Ink;
    int thickness = 1;     // 0 thin, 1 medium, 2 bold
    bool filled = false;   // Rect only
    quint32 seed = 0;      // keeps the sketchy wobble the same forever
    QString text;          // Text only
    double fontSize = 28;  // Text only
    QString picture;       // Picture only: its file name in the PictureStore

    // Of the ideal shape, without wobble or stroke width.
    QRectF bounds() const;
    double strokeWidth() const; // 2, 4 or 8 in board units
    // Whether a point is on the visible thing, give or take `tolerance` board units.
    // An unfilled rectangle is hit on its outline only.
    bool hit(QPointF point, double tolerance) const;
    // Whether the segment a-b touches it; used by the eraser so fast moves skip nothing.
    bool hitBySegment(QPointF a, QPointF b, double tolerance) const;
    // Moved and scaled so that the box `from` becomes `to`. Text scales its font
    // evenly; stroke thickness stays.
    Element mapped(const QRectF &from, const QRectF &to) const;

    QJsonObject toJson() const;
    static std::optional<Element> fromJson(const QJsonObject &json); // nullopt if unusable

    bool operator==(const Element &) const = default;
};

QString newElementId();
quint32 newSeed();

}
