#include "board/picturestore.h"

#include <QRegularExpression>

namespace scrapbook {

// TODO: not written yet.
PictureStore::Added PictureStore::add(const QByteArray &) const { return {{}, {}, QStringLiteral("not written yet")}; }
PictureStore::Added PictureStore::add(const QImage &) const { return {{}, {}, QStringLiteral("not written yet")}; }

QString PictureStore::pathOf(const QString &name) const
{
    return validName(name) ? m_folder + u'/' + name : QString();
}

bool PictureStore::validName(const QString &name)
{
    static const QRegularExpression valid(QStringLiteral("\\A[0-9a-f]{32}\\.(png|jpg|webp|gif|svg|bmp)\\z"));
    return valid.matchView(name).hasMatch();
}

}
