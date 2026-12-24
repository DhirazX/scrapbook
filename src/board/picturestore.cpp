#include "board/picturestore.h"

#include "common/paths.h"
#include "common/safefile.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QMutex>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <algorithm>

namespace scrapbook {
namespace {

// Decoded, 64 megapixels are 256 MB, which is also the most that Qt decodes by default.
constexpr qint64 kMaxPixels = 64 * 1024 * 1024;
constexpr int kMaxSide = 32767;
constexpr qsizetype kMaxBytes = 100 * 1024 * 1024;
constexpr qsizetype kMaxSvgBytes = 10 * 1024 * 1024; // a few characters of it can be a lot of work
constexpr int kSvgTrialSide = 256;

// One picture at a time, so that adding many together does not need all the memory.
QMutex decoding;
QMutex repairing;

QString tr(const char *text)
{
    return QCoreApplication::translate("PictureStore", text);
}

bool startsSvg(const QByteArray &file)
{
    if (!file.first(std::min<qsizetype>(file.size(), 64)).trimmed().contains('<'))
        return false; // spares other files the parser
    QXmlStreamReader xml(file);
    xml.setNamespaceProcessing(false);
    return xml.readNextStartElement() && xml.qualifiedName() == QLatin1String("svg");
}

// By content, whatever a name or a sender claims. Also the ending of the file's name and
// Qt's name for the format. Empty for anything else.
QByteArray typeOf(const QByteArray &file)
{
    if (file.startsWith("\x89PNG\r\n\x1a\n"))
        return "png";
    if (file.startsWith("\xff\xd8\xff"))
        return "jpg";
    if (file.startsWith("GIF87a") || file.startsWith("GIF89a"))
        return "gif";
    if (file.startsWith("RIFF") && file.mid(8, 4) == "WEBP")
        return "webp";
    if (file.startsWith("BM"))
        return "bmp";
    return startsSvg(file) ? "svg" : "";
}

bool tooLarge(QSize size)
{
    return size.width() > kMaxSide || size.height() > kMaxSide || qint64(size.width()) * size.height() > kMaxPixels;
}

// Qt's SVG reader opens any file that an <image> names, now and each time it is drawn.
// So only pictures written into the SVG itself are let through, and only of kinds that
// cannot name files in turn. Returns "" or why not.
QString problemInSvg(const QByteArray &file)
{
    QXmlStreamReader xml(file);
    xml.setNamespaceProcessing(false); // as Qt's reader, which takes any prefix as it is
    qint64 pixels = 0;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.qualifiedName() == QLatin1String("a"))
            continue; // where a link leads does not matter, as nobody follows it
        const QXmlStreamAttributes attributes = xml.attributes();
        for (const QXmlStreamAttribute &attribute : attributes) {
            const QStringView name = attribute.qualifiedName();
            if (name != QLatin1String("href") && !name.endsWith(QLatin1String(":href")))
                continue;
            const QStringView link = attribute.value().trimmed();
            if (link.isEmpty() || link.startsWith(u'#'))
                continue;
            const QLatin1String base64("base64,");
            const qsizetype at = link.lastIndexOf(base64);
            if (!link.startsWith(QLatin1String("data:")) || at < 0)
                return tr("This SVG uses other files, which cannot be kept with it.");
            QByteArray inside = QByteArray::fromBase64(link.sliced(at + base64.size()).toLatin1());
            const QByteArray type = typeOf(inside);
            if (type.isEmpty() || type == "svg")
                return tr("This SVG holds something that cannot be shown.");
            QBuffer buffer(&inside);
            const QSize size = QImageReader(&buffer, type).size();
            pixels += qint64(size.width()) * size.height();
            if (!size.isValid() || tooLarge(size) || pixels > kMaxPixels)
                return tr("The pictures in this SVG are too large.");
        }
    }
    return xml.hasError() ? tr("This picture is damaged and cannot be opened.") : QString();
}

// Whether it can really be shown. Fills in the size or the error.
PictureStore::Added tryOut(QByteArray file, const QByteArray &type)
{
    if (type.isEmpty())
        return {{}, {}, tr("This is not a picture that can be shown here.")};
    if (!QImageReader::supportedImageFormats().contains(type))
        return {{}, {}, tr("%1 pictures cannot be shown on this computer.").arg(QString::fromLatin1(type).toUpper())};
    if (file.size() > (type == "svg" ? kMaxSvgBytes : kMaxBytes))
        return {{}, {}, tr("This picture file is too large.")};
    if (type == "svg") {
        if (const QString problem = problemInSvg(file); !problem.isEmpty())
            return {{}, {}, problem};
    }

    const QMutexLocker lock(&decoding);
    QBuffer buffer(&file);
    QImageReader reader(&buffer, type);
    reader.setAutoDetectImageFormat(false);
    QSize size = reader.size();
    if (tooLarge(size))
        return {{}, {}, tr("This picture is too large (%1 × %2 pixels).").arg(size.width()).arg(size.height())};
    const bool turned = reader.transformation() & QImageIOHandler::TransformationRotate90;
    if (type == "jpg" && size.isValid()) // much quicker, and still reads all of it
        reader.setScaledSize((size / 8).expandedTo({1, 1}));
    else if (type == "svg" && size.isValid())
        reader.setScaledSize(size.scaled(kSvgTrialSide, kSvgTrialSide, Qt::KeepAspectRatio).expandedTo({1, 1}));
    const QImage image = reader.read();
    if (image.isNull())
        return {{}, {}, tr("This picture is damaged and cannot be opened.")};
    if (!size.isValid())
        size = image.size();
    if (size.isEmpty() || tooLarge(size))
        return {{}, {}, tr("This picture has no usable size.")};
    return {{}, turned ? size.transposed() : size, {}};
}

QString problemWith(const QString &folder)
{
    // Only the default boards folder is made when it is not there yet. One that was chosen
    // may be on a drive that is not connected.
    const QString boards = QFileInfo(folder).path();
    if (folder.isEmpty())
        return tr("There is no folder for pictures.");
    if (QFileInfo(boards).isDir() || QDir::cleanPath(boards) == defaultRoot() + QStringLiteral("/boards"))
        return {};
    return tr("The boards folder %1 is missing. If it is on another drive, connect it and try again.").arg(boards);
}

// Returns "" or what went wrong.
QString keep(const QString &folder, const QString &name, const QByteArray &file)
{
    const QString path = folder + u'/' + name;
    WriteResult result;
    for (int tries = 0; tries < 5; ++tries) { // other programs may be at the same one
        result = createFile(path, file);
        if (result.status == WriteResult::Conflict) {
            const QMutexLocker lock(&repairing);
            result = writeFile(path, file, {}, folder + QStringLiteral("/.damaged"), OnConflict::Overwrite);
        }
        if (result.status != WriteResult::Conflict)
            break;
    }
    const bool kept = result.status == WriteResult::Saved || result.status == WriteResult::Unchanged;
    return kept ? QString() : tr("The picture could not be kept. %1").arg(result.error);
}

PictureStore::Added addAs(const QString &folder, const QByteArray &file, const QByteArray &type, QSize size)
{
    const QByteArray hash = QCryptographicHash::hash(file, QCryptographicHash::Sha256).toHex().first(32);
    const QString name = QString::fromLatin1(hash + '.' + type);
    if (const QString problem = keep(folder, name, file); !problem.isEmpty())
        return {{}, {}, problem};
    return {name, size, {}};
}

}

PictureStore::Added PictureStore::add(const QByteArray &file) const
{
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return {{}, {}, problem};
    const QByteArray type = typeOf(file);
    const Added tried = tryOut(file, type);
    return tried.error.isEmpty() ? addAs(m_folder, file, type, tried.size) : tried;
}

PictureStore::Added PictureStore::add(const QImage &image) const
{
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return {{}, {}, problem};
    if (image.isNull())
        return {{}, {}, tr("There is no picture to add.")};
    if (tooLarge(image.size()))
        return {{}, {}, tr("This picture is too large (%1 × %2 pixels).").arg(image.width()).arg(image.height())};
    QByteArray file;
    QBuffer buffer(&file);
    if (!QImageWriter(&buffer, "png").write(image))
        return {{}, {}, tr("This picture cannot be kept as a file.")};
    if (file.size() > kMaxBytes)
        return {{}, {}, tr("This picture file is too large.")};
    return addAs(m_folder, file, "png", image.size());
}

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
