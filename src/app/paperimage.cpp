#include "app/paperimage.h"

#include <QPainter>

namespace scrapbook {

QImage PaperImage::requestImage(const QString &id, QSize *size, const QSize &)
{
    const QImage grain(QStringLiteral(":/assets/paper/grain.png"));
    QImage tile(grain.size(), QImage::Format_RGB32); // no alpha, so it is drawn without blending
    if (!tile.isNull()) {
        tile.fill(QColor(u'#' + id.section(u'/', 0, 0)));
        QPainter painter(&tile);
        painter.setOpacity(id.section(u'/', 1, 1).toDouble());
        painter.drawImage(0, 0, grain);
    }
    if (size)
        *size = tile.size();
    return tile;
}

}
