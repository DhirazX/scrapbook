// How pictures get onto the board: pasted, dropped or chosen. Files are read and kept on
// a thread, one after the other; what is asked for together arrives together, as one step.
#include "board/boardcanvas.h"
#include "board/picturestore.h"

#include <QBuffer>
#include <QClipboard>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QRegularExpression>
#include <QtConcurrentRun>

#include <algorithm>
#include <array>
#include <cmath>

namespace scrapbook {
namespace {

constexpr qint64 kMostBytes = 200LL * 1024 * 1024; // do not even read a film
const QString kWords = QStringLiteral("application/x-scrapbook-words"); // dragged out of the notes; see WritingArea.qml
const QString kAnyImage = QStringLiteral("application/x-qt-image"); // Qt offers it in every format it can write

// A picture as it was handed over; exactly one of these is set.
struct Source {
    QString path;
    QByteArray bytes;
    QImage image;
};

// Best first: the ones that lose nothing.
constexpr std::array<std::pair<QLatin1StringView, QLatin1StringView>, 6> kFormats{{
    {QLatin1StringView("image/png"), QLatin1StringView("png")},
    {QLatin1StringView("image/jpeg"), QLatin1StringView("jpg")},
    {QLatin1StringView("image/webp"), QLatin1StringView("webp")},
    {QLatin1StringView("image/gif"), QLatin1StringView("gif")},
    {QLatin1StringView("image/svg+xml"), QLatin1StringView("svg")},
    {QLatin1StringView("image/bmp"), QLatin1StringView("bmp")},
}};

// Real words, not just the address that some programs send along with a picture.
bool hasWords(const QMimeData &data)
{
    if (!data.hasFormat(QStringLiteral("text/plain")))
        return false;
    static const QRegularExpression address(QStringLiteral("\\A\\s*(?:[a-z][a-z0-9+.-]*:\\S+)?\\s*\\z"),
                                            QRegularExpression::CaseInsensitiveOption);
    return !address.matchView(data.text()).hasMatch();
}

QStringList localFiles(const QMimeData &data)
{
    QStringList paths;
    for (const QUrl &url : data.urls())
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    return paths;
}

// Chromium hands over the file behind a dragged picture like this.
QString namedFile(const QMimeData &data)
{
    static const QRegularExpression named(QStringLiteral("\\Aapplication/octet-stream;.*name=.*\\.(png|jpe?g|webp|gif|svg|bmp)\"?\\z"),
                                          QRegularExpression::CaseInsensitiveOption);
    for (const QString &format : data.formats())
        if (named.matchView(format).hasMatch())
            return format;
    return {};
}

// Whether there is a picture, without asking the other program for it.
bool offersPicture(const QMimeData &data)
{
    return data.hasImage() || !namedFile(data).isEmpty()
        || std::ranges::any_of(kFormats, [&](const auto &f) { return data.hasFormat(f.first); });
}

QList<Source> sourcesIn(const QMimeData &data)
{
    QList<Source> sources;
    for (const QString &path : localFiles(data))
        sources.append(Source{path, {}, {}});
    if (!sources.isEmpty() || !offersPicture(data) || hasWords(data))
        return sources;
    for (const auto &[mime, suffix] : kFormats)
        if (data.hasFormat(mime))
            if (const QByteArray bytes = data.data(mime); !bytes.isEmpty())
                return {{{}, bytes, {}}};
    if (const QString file = namedFile(data); !file.isEmpty())
        if (const QByteArray bytes = data.data(file); !bytes.isEmpty())
            return {{{}, bytes, {}}};
    return {{{}, {}, qvariant_cast<QImage>(data.imageData())}};
}

PictureStore::Added keep(const Source &source, const PictureStore &store)
{
    if (!source.image.isNull())
        return store.add(source.image);
    if (source.path.isEmpty())
        return source.bytes.isEmpty() ? PictureStore::Added{{}, {}, BoardCanvas::tr("It could not be read.")}
                                      : store.add(source.bytes);
    const QFileInfo info(source.path);
    if (info.isDir())
        return {{}, {}, BoardCanvas::tr("It is a folder.")};
    if (!info.exists())
        return {{}, {}, BoardCanvas::tr("It is no longer there.")};
    if (!info.isFile()) // reading a pipe could take forever
        return {{}, {}, BoardCanvas::tr("It is not a picture.")};
    if (info.size() > kMostBytes)
        return {{}, {}, BoardCanvas::tr("It is too large.")};
    QFile file(source.path);
    if (!file.open(QIODevice::ReadOnly))
        return {{}, {}, BoardCanvas::tr("It could not be read.")};
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return {{}, {}, BoardCanvas::tr("It could not be read.")};
    return store.add(bytes);
}

// Side by side in rows, around a point. `view` is how much of the board can be seen: a
// picture alone takes up to half of it, several share most of it. Never above full size.
QList<QRectF> arranged(const QList<QSize> &sizes, QSizeF view, QPointF centre, double gap)
{
    const int count = int(sizes.size());
    const int across = int(std::ceil(std::sqrt(count))), down = (count + across - 1) / across;
    const auto share = [&](double length, int n) {
        return std::max(1.0, std::min(length / 2, (length * 0.8 - (n - 1) * gap) / n));
    };
    const QSizeF cell(share(view.width(), across), share(view.height(), down));
    QList<QRectF> places;
    double x = 0, y = 0, tallest = 0, widest = 0;
    for (int i = 0; i < count; ++i) {
        if (i > 0 && i % across == 0) {
            y += tallest + gap;
            x = tallest = 0;
        }
        const QSizeF full = sizes[i];
        const double scale = std::min({1.0, cell.width() / full.width(), cell.height() / full.height()});
        const QSizeF size(std::max(1.0, std::round(full.width() * scale)), std::max(1.0, std::round(full.height() * scale)));
        places.append(QRectF(QPointF(x, y), size));
        x += size.width() + gap;
        tallest = std::max(tallest, size.height());
        widest = std::max(widest, x - gap);
    }
    const QPointF by(std::round(centre.x() - widest / 2), std::round(centre.y() - (y + tallest) / 2));
    for (QRectF &place : places)
        place.translate(by);
    return places;
}

// A copied picture, for this board and for other programs. Its file is only read, and
// turned into another format, if one of them asks; it never changes.
class CopiedPicture : public QMimeData
{
public:
    explicit CopiedPicture(const QString &path) : m_path(path)
    {
        const QString suffix = QFileInfo(path).suffix();
        for (const auto &[mime, ending] : kFormats)
            if (suffix == ending)
                m_format = mime;
    }
    QStringList formats() const override { return QMimeData::formats() << m_format << kAnyImage; }
    bool hasFormat(const QString &type) const override { return formats().contains(type); }

protected:
    QVariant retrieveData(const QString &type, QMetaType wanted) const override
    {
        if (type == kAnyImage) {
            QImageReader reader(m_path);
            reader.setAutoTransform(true);
            const QImage image = reader.read();
            return image.isNull() ? QVariant() : QVariant(image);
        }
        if (type == m_format) {
            QFile file(m_path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        }
        return QMimeData::retrieveData(type, wanted);
    }

private:
    QString m_path;
    QString m_format;
};

}

void BoardCanvas::setUpPictures()
{
    setFlag(ItemAcceptsDrops);
    m_pictureThread.setMaxThreadCount(1); // keeps their order
    connect(&m_pictureWatcher, &QFutureWatcherBase::finished, this, [this] {
        if (!m_asked.empty() && m_asked.front().done.isFinished())
            placeNext();
    });
    // Closing the window waits for them anyway; this is for being told to quit.
    connect(qGuiApp, &QCoreApplication::aboutToQuit, this, &BoardCanvas::finishPictures);
}

bool BoardCanvas::addFrom(const QMimeData *data, QPointF centre)
{
    const QList<Source> sources = data ? sourcesIn(*data) : QList<Source>();
    if (sources.isEmpty() || !m_document || !m_editable)
        return false;
    const QSizeF seen = size().isEmpty() ? QSizeF(800, 600) : size();
    Asked asked{m_document, m_page, m_pictureFolder, centre, seen / m_zoom,
                std::max(1.0, std::round(16 / m_zoom)), {}, {}};
    for (const Source &source : sources)
        asked.names.append(QFileInfo(source.path).fileName());
    asked.done = QtConcurrent::run(&m_pictureThread, [sources, store = PictureStore(m_pictureFolder)] {
        QList<PictureStore::Added> added;
        for (const Source &source : sources)
            added.append(keep(source, store));
        return added;
    });
    m_pictureProblem.clear();
    m_asked.push_back(std::move(asked));
    if (m_asked.size() == 1)
        m_pictureWatcher.setFuture(m_asked.front().done);
    emit picturesChanged();
    return true;
}

// Puts the pictures that were asked for first on the board. False if any is missing.
bool BoardCanvas::placeNext()
{
    const Asked asked = std::move(m_asked.front());
    m_asked.pop_front();
    if (!m_asked.empty())
        m_pictureWatcher.setFuture(m_asked.front().done);

    QList<Element> pictures;
    QList<QSize> sizes;
    QString problem;
    int missing = 0;
    const QList<PictureStore::Added> results = asked.done.result();
    for (qsizetype i = 0; i < results.size(); ++i) {
        const PictureStore::Added &added = results[i];
        if (added.name.isEmpty()) {
            if (++missing == 1)
                problem = asked.names[i].isEmpty() ? tr("The picture was not added. %1").arg(added.error)
                                                   : tr("“%1” was not added. %2").arg(asked.names[i], added.error);
            continue;
        }
        Element e;
        e.id = newElementId();
        e.type = Element::Picture;
        e.picture = added.name;
        e.seed = newSeed();
        pictures.append(e);
        sizes.append(added.size.expandedTo({1, 1}));
    }
    if (missing > 1)
        problem += u' ' + (missing == 2 ? tr("Nor was one more.") : tr("Nor were %1 more.").arg(missing - 1));

    if (!pictures.isEmpty()) {
        if (asked.document && asked.document == m_document && asked.page == m_page
            && asked.folder == m_pictureFolder && m_editable) {
            const QList<QRectF> places = arranged(sizes, asked.view, asked.centre, asked.gap);
            for (qsizetype i = 0; i < pictures.size(); ++i) {
                pictures[i].pos = places[i].topLeft();
                pictures[i].size = places[i].size();
            }
            // Someone who went on drawing or typing meanwhile is not interrupted.
            if (m_gesture == NoGesture && !m_editingText)
                addAndSelect(pictures);
            else
                m_document->add(pictures);
        } else {
            problem = tr("The picture was not added, because its page was closed meanwhile.");
        }
    }
    if (!problem.isEmpty())
        m_pictureProblem = problem;
    emit picturesChanged();
    return problem.isEmpty();
}

bool BoardCanvas::finishPictures()
{
    finish();
    bool all = true;
    while (!m_asked.empty()) {
        m_asked.front().done.waitForFinished();
        all = placeNext() && all;
    }
    return all;
}

void BoardCanvas::setPictureProblem(const QString &problem)
{
    if (problem == m_pictureProblem)
        return;
    m_pictureProblem = problem;
    emit picturesChanged();
}

void BoardCanvas::addPictures(const QList<QUrl> &files, const QString &page)
{
    if (page != m_page) {
        setPictureProblem(tr("The picture was not added, because its page was closed meanwhile."));
        return;
    }
    QMimeData data;
    data.setUrls(files);
    addFrom(&data, toBoard({width() / 2, height() / 2}));
}

bool BoardCanvas::pastePictures()
{
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data || !m_document || !m_editable)
        return false;
    const QStringList files = localFiles(*data);
    const bool pictures = std::ranges::any_of(files, [](const QString &path) {
        const QString suffix = QFileInfo(path).suffix().toLower();
        return suffix == u"jpeg" || std::ranges::any_of(kFormats, [&](const auto &f) { return suffix == f.second; });
    });
    if (files.isEmpty() ? !offersPicture(*data) || hasWords(*data) : !pictures)
        return false;
    paste();
    return true;
}

QMimeData *BoardCanvas::copiedPicture(const Element &e) const
{
    return new CopiedPicture(PictureStore(m_pictureFolder).pathOf(e.picture));
}

// ---- dropping

void BoardCanvas::dragOver(QDropEvent *event)
{
    const QMimeData &data = *event->mimeData();
    if (data.hasFormat(kWords)) { // whatever else it may look like
        event->setDropAction(m_document && m_editable ? Qt::CopyAction : Qt::IgnoreAction);
        event->setAccepted(m_document && m_editable);
        setPictureOver(event->isAccepted());
        return;
    }
    // A picture in a browser may come as nothing but its address; the drop then says what to do.
    const bool welcome = m_document && m_editable
        && (!localFiles(data).isEmpty() || (offersPicture(data) && !hasWords(data)) || (data.hasHtml() && data.hasUrls()));
    // Always a copy: after a move, a file manager would delete the original.
    event->setDropAction(welcome ? Qt::CopyAction : Qt::IgnoreAction);
    event->setAccepted(welcome);
    setPictureOver(welcome);
}

void BoardCanvas::dropAt(QDropEvent *event, QPointF board)
{
    dragOver(event);
    setPictureOver(false);
    if (!event->isAccepted())
        return;
    finish();
    if (event->mimeData()->hasFormat(kWords)) {
        addWords(event->mimeData()->text(), board);
        return;
    }
    if (addFrom(event->mimeData(), board))
        return;
    event->setDropAction(Qt::IgnoreAction);
    event->ignore();
    if (event->mimeData()->html().contains(QLatin1String("<img"), Qt::CaseInsensitive))
        setPictureProblem(tr("That picture is still on the web. Copy the picture itself, then paste it here."));
}

void BoardCanvas::setPictureOver(bool over)
{
    if (over == m_pictureOver)
        return;
    m_pictureOver = over;
    emit pictureOverChanged();
}

void BoardCanvas::dragEnterEvent(QDragEnterEvent *event) { dragOver(event); }
void BoardCanvas::dragMoveEvent(QDragMoveEvent *event) { dragOver(event); }
void BoardCanvas::dragLeaveEvent(QDragLeaveEvent *) { setPictureOver(false); }
void BoardCanvas::dropEvent(QDropEvent *event) { dropAt(event, toBoard(event->position())); }

void PictureCatcher::dragEnterEvent(QDragEnterEvent *event) { dragMoveEvent(event); }
void PictureCatcher::dragMoveEvent(QDragMoveEvent *event)
{
    if (m_canvas && !event->mimeData()->hasFormat(kWords)) // which come from here
        m_canvas->dragOver(event);
    else
        event->ignore();
}
void PictureCatcher::dragLeaveEvent(QDragLeaveEvent *)
{
    if (m_canvas)
        m_canvas->setPictureOver(false);
}
void PictureCatcher::dropEvent(QDropEvent *event)
{
    if (m_canvas)
        m_canvas->dropAt(event, m_canvas->toBoard({m_canvas->width() / 2, m_canvas->height() / 2}));
}

}
