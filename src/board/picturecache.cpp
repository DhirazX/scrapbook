#include "board/picturecache.h"

#include "board/picturestore.h"

#include <QColorSpace>
#include <QFileInfo>
#include <QImageReader>

#include <algorithm>
#include <cmath>

namespace scrapbook {
namespace {

constexpr int kThreads = 2; // each may hold a whole photo while it works
constexpr int kLargestDrawing = -4; // the level a drawing made of lines goes up to

// Halves are what JPEG can decode directly, and leave a picture alone during small zooms.
QSize sized(QSize natural, int level)
{
    const double by = std::exp2(-level);
    return {std::max(1, int(std::ceil(natural.width() * by))), std::max(1, int(std::ceil(natural.height() * by)))};
}

qint64 cost(QSize size) { return qint64(size.width()) * size.height() * 4 * 4 / 3; } // with mipmaps

bool isDrawing(const QString &name) { return name.endsWith(QLatin1String(".svg")); }

// The smallest that still has a pixel for each one shown.
int levelFor(QSize natural, QSizeF shown, bool drawing)
{
    const double spare = std::min(natural.width() / std::max(shown.width(), 1.0),
                                  natural.height() / std::max(shown.height(), 1.0));
    int level = std::max(int(std::floor(std::log2(spare) + 1e-6)), drawing ? kLargestDrawing : 0);
    while (std::max(sized(natural, level).width(), sized(natural, level).height()) > PictureCache::MaxSide)
        ++level;
    return level;
}

bool hasHoles(const QImage &image)
{
    if (!image.hasAlphaChannel())
        return false;
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        if (std::any_of(line, line + image.width(), [](QRgb c) { return qAlpha(c) < 250; }))
            return true;
    }
    return false;
}

void roundCorners(QImage &image)
{
    const int w = image.width(), h = image.height();
    const double radius = std::min(w, h) * PictureCache::Rounding;
    const int n = int(std::ceil(radius));
    for (int y = 0; y < n; ++y) {
        auto *top = reinterpret_cast<QRgb *>(image.scanLine(y));
        auto *bottom = reinterpret_cast<QRgb *>(image.scanLine(h - 1 - y));
        for (int x = 0; x < n; ++x) {
            const double away = std::hypot(radius - x - 0.5, radius - y - 0.5);
            const int alpha = int(std::lround(255 * std::clamp(radius - away + 0.5, 0.0, 1.0)));
            for (QRgb *pixel : {top + x, top + w - 1 - x, bottom + x, bottom + w - 1 - x}) {
                const QRgb c = *pixel;
                *pixel = qRgba(qRed(c) * alpha / 255, qGreen(c) * alpha / 255, qBlue(c) * alpha / 255, alpha);
            }
        }
    }
}

}

PictureCache::PictureCache(QString folder, qint64 budget, QObject *parent)
    : QObject(parent), m_folder(std::move(folder)), m_budget(budget)
{
    m_pool.setMaxThreadCount(kThreads);
    m_pool.setThreadPriority(QThread::LowPriority);
}

PictureCache::~PictureCache()
{
    m_pool.waitForDone();
}

void PictureCache::want(const QList<Want> &wants)
{
    ++m_turn;
    m_queue.clear();
    QStringList names; // one picture may be on a page several times
    QHash<QString, QSizeF> sizes;
    for (const Want &w : wants) {
        QSizeF &size = sizes[w.name];
        if (size.isEmpty())
            names.append(w.name);
        size = size.expandedTo(w.size).expandedTo({1, 1});
    }

    QList<Job> sharper;
    qint64 planned = 0;
    for (const QString &name : std::as_const(names)) {
        Picture &p = m_pictures[name];
        p.wanted = m_turn;
        if (!p.problem.isEmpty())
            continue;
        const QSizeF size = sizes.value(name);
        if (p.natural.isEmpty()) {
            if (!p.loading)
                m_queue.append({name, size, {}});
            continue;
        }
        int level = levelFor(p.natural, size, isDrawing(name));
        // Rather a little soft than not there at all.
        while (planned + cost(sized(p.natural, level)) > m_budget && cost(sized(p.natural, level)) > 64 << 10)
            ++level;
        // One step too sharp is not worth reading it again.
        const bool good = p.bytes > 0 && (p.level == level || (p.level == level - 1 && planned + p.bytes <= m_budget));
        planned += good ? p.bytes : cost(sized(p.natural, level));
        if (!good && !p.loading)
            sharper.append({name, size, level});
    }
    m_queue += sharper;

    // What is out of view may stay for a quick way back, but only in a quarter of the budget.
    QList<std::pair<quint64, QString>> spare;
    for (auto it = m_pictures.cbegin(); it != m_pictures.cend(); ++it)
        if (it->wanted != m_turn && !it->loading)
            spare.append({it->wanted, it.key()});
    std::sort(spare.begin(), spare.end());
    for (const auto &[turn, name] : std::as_const(spare)) {
        const Picture &p = m_pictures[name];
        // Without a picture there is nothing to keep, and a missing file may be back next time.
        if (p.bytes > 0 && std::max(m_bytes, planned) <= m_budget / 4)
            continue;
        m_bytes -= p.bytes;
        m_ready.removeAll(name);
        m_pictures.remove(name);
    }
    start();
}

void PictureCache::start()
{
    while (m_running < kThreads && !m_queue.isEmpty()) {
        const Job job = m_queue.takeFirst();
        m_pictures[job.name].loading = true;
        ++m_running;
        m_pool.start([this, job, path = PictureStore(m_folder).pathOf(job.name)] {
            Decoded decoded = read(path, job.size, job.level);
            QMetaObject::invokeMethod(this, [this, name = job.name, decoded = std::move(decoded)] {
                finished(name, decoded);
            }, Qt::QueuedConnection);
        });
    }
}

void PictureCache::finished(const QString &name, const Decoded &decoded)
{
    --m_running;
    Picture &p = m_pictures[name]; // never forgotten while loading
    p.loading = false;
    if (decoded.problem.isEmpty()) {
        m_bytes += cost(decoded.image.size()) - p.bytes;
        p.bytes = cost(decoded.image.size());
        p.natural = decoded.natural;
        p.level = decoded.level;
        p.seeThrough = decoded.seeThrough;
        p.image = decoded.image;
    } else {
        p.problem = decoded.problem; // whatever was read before stays on screen
    }
    if (!m_ready.contains(name))
        m_ready.append(name);
    start();
    emit changed();
}

void PictureCache::forget()
{
    for (Picture &p : m_pictures) {
        p.bytes = 0;
        p.image = {};
    }
    m_ready.clear();
    m_bytes = 0;
}

std::optional<PictureCache::Ready> PictureCache::take(qint64 most)
{
    if (m_ready.isEmpty() || m_pictures[m_ready.first()].image.sizeInBytes() > most)
        return {};
    const QString name = m_ready.takeFirst();
    Picture &p = m_pictures[name];
    return Ready{name, std::exchange(p.image, {}), p.seeThrough};
}

// On another thread.
PictureCache::Decoded PictureCache::read(const QString &path, QSizeF size, std::optional<int> level)
{
    Decoded out;
    if (!QFileInfo::exists(path)) {
        out.problem = tr("Picture not found");
        return out;
    }
    // Told the format, Qt loads just the plugin for it instead of trying them all.
    QImageReader reader(path, QFileInfo(path).suffix().toLatin1());
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const bool sideways = reader.transformation() & QImageIOHandler::TransformationRotate90;
    out.natural = sideways ? reader.size().transposed() : reader.size();
    if (!out.natural.isEmpty()) {
        out.level = level.value_or(levelFor(out.natural, size, isDrawing(path)));
        const QSize target = sized(out.natural, out.level);
        if (out.level != 0)
            reader.setScaledSize(sideways ? target.transposed() : target);
        out.image = reader.read();
    }
    if (out.image.isNull()) {
        out.problem = tr("This picture cannot be shown");
        return out;
    }
    if (const QColorSpace space = out.image.colorSpace(); space.isValid() && space != QColorSpace(QColorSpace::SRgb)) {
        const QImage converted = out.image.convertedToColorSpace(QColorSpace::SRgb, QImage::Format_ARGB32_Premultiplied);
        if (!converted.isNull())
            out.image = converted;
    }
    out.image.convertTo(QImage::Format_ARGB32_Premultiplied); // the one that needs no more work to upload
    out.seeThrough = hasHoles(out.image);
    if (!out.seeThrough)
        roundCorners(out.image);
    return out;
}

}
