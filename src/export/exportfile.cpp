#include "export/exportfile.h"

#include "common/safefile.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QLocale>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <utility>

namespace scrapbook {
namespace {

constexpr double kRow = 38;          // at a text size of 22, as in the app
constexpr double kPageWidth = 1040;  // of a sheet, in the same units
constexpr double kMargin = 100;
constexpr double kColumn = 700;      // of the writing in a picture
constexpr double kAround = 48;       // a picture's edge
constexpr double kPixels = 2;        // per unit in pictures, if they do not get too large
constexpr double kMostPixels = 50e6;
constexpr double kLongestSide = 16000;

QString tr(const char *text) { return QCoreApplication::translate("scrapbook::Export", text); }

void drawRules(QPainter &painter, const QColor &rule, double top, double bottom, double width)
{
    if (!rule.isValid())
        return;
    painter.setPen(QPen(rule, 1));
    for (double y = top + kRow; y <= bottom; y += kRow)
        painter.drawLine(QPointF(0, y), QPointF(width, y));
}

QByteArray pdfOf(const ExportJob &job, QString *error)
{
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter pdf(&buffer);
        pdf.setTitle(job.name);
        pdf.setCreator(QStringLiteral("scrapbook"));
        pdf.setResolution(600);
        const bool letter = QLocale().measurementSystem() == QLocale::ImperialUSSystem;
        const QPageSize sheet(letter ? QPageSize::Letter : QPageSize::A4);
        pdf.setPageSize(sheet);
        pdf.setPageMargins({});
        const QRectF drawn = drawingBounds(job.elements);
        const bool wide = drawn.width() > drawn.height();
        if (job.what == ExportWhat::Drawing)
            pdf.setPageOrientation(wide ? QPageLayout::Landscape : QPageLayout::Portrait);

        QPainter painter;
        if (!painter.begin(&pdf)) {
            *error = tr("The PDF could not be made.");
            return {};
        }
        bool first = true;
        if (job.what != ExportWhat::Drawing) {
            const double scale = pdf.width() / kPageWidth;
            const double height = pdf.height() / scale;
            const int fit = int((height - 2 * kMargin) / kRow);
            const Writing writing(job.notes, job.writing, kPageWidth - 2 * kMargin, kRow);
            const QList<int> starts = writing.pages(fit);
            for (qsizetype i = 0; i < starts.size(); ++i) {
                if (!std::exchange(first, false))
                    pdf.newPage();
                painter.save();
                painter.scale(scale, scale);
                if (job.paper.isValid()) {
                    painter.fillRect(QRectF(0, 0, kPageWidth, height + 1), job.paper);
                    drawRules(painter, job.rule, kMargin, height - kMargin / 2, kPageWidth);
                }
                painter.translate(kMargin, kMargin);
                writing.paint(painter, starts[i], i + 1 < starts.size() ? starts[i + 1] : writing.rows());
                painter.restore();
            }
        }
        if (job.what != ExportWhat::Writing) {
            if (!std::exchange(first, false)) {
                pdf.setPageOrientation(wide ? QPageLayout::Landscape : QPageLayout::Portrait);
                pdf.newPage();
            }
            // On one sheet, and never larger than on screen, which would look coarse.
            const double unit = pdf.resolution() / 96.0;
            const double edge = 50 * unit;
            const double scale = std::min({(pdf.width() - 2 * edge) / drawn.width(), (pdf.height() - 2 * edge) / drawn.height(), unit});
            if (job.paper.isValid())
                painter.fillRect(QRectF(0, 0, pdf.width(), pdf.height()), job.paper);
            painter.translate(pdf.width() / 2.0, pdf.height() / 2.0);
            painter.scale(scale, scale);
            painter.translate(-drawn.center());
            // Pictures need fewer dots than lines.
            paintDrawing(painter, job.elements, job.drawing, std::min(scale, unit * 0.5));
        }
        if (!painter.end()) {
            *error = tr("The PDF could not be made.");
            return {};
        }
    }
    return data;
}

QByteArray pictureOf(const ExportJob &job, QString *error)
{
    const bool words = job.what != ExportWhat::Drawing, drawing = job.what != ExportWhat::Writing;
    const QRectF drawn = drawing ? drawingBounds(job.elements) : QRectF();
    const Writing writing(words ? job.notes : QString(), job.writing, kColumn, kRow);
    const double column = words ? kColumn + 2 * kAround : 0;
    const double wordsHeight = words ? writing.rows() * kRow + 2 * kAround : 0;
    const double width = column + (drawing ? drawn.width() + 2 * kAround : 0);
    const double height = std::max(wordsHeight, drawing ? drawn.height() + 2 * kAround : 0);
    const double scale = std::min({kPixels, std::sqrt(kMostPixels / (width * height)), kLongestSide / std::max(width, height)});

    QImage image(QSize(std::max(1, int(std::ceil(width * scale))), std::max(1, int(std::ceil(height * scale)))),
                 job.paper.isValid() ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        *error = tr("There is not enough memory for this picture.");
        return {};
    }
    image.fill(job.paper.isValid() ? job.paper : QColor(Qt::transparent));
    QPainter painter(&image);
    painter.scale(scale, scale);
    if (words) {
        if (job.paper.isValid())
            drawRules(painter, job.rule, kAround, height - 1, column);
        painter.save();
        painter.translate(kAround, kAround);
        writing.paint(painter, 0, writing.rows());
        painter.restore();
    }
    if (words && drawing && job.rule.isValid()) {
        painter.setPen(QPen(job.rule, 1.5));
        painter.drawLine(QPointF(column, 0), QPointF(column, height));
    }
    if (drawing) {
        painter.translate(QPointF(column + kAround, kAround) - drawn.topLeft());
        paintDrawing(painter, job.elements, job.drawing, scale);
    }
    painter.end();

    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG"))
        *error = tr("The picture could not be made.");
    return data;
}

QByteArray markdownOf(const QString &notes)
{
    QString text = notes;
    if (!text.isEmpty() && !text.endsWith(u'\n'))
        text += u'\n';
    return text.toUtf8();
}

QString numbered(const QString &name, int n) { return n == 1 ? name : QStringLiteral("%1 (%2)").arg(name).arg(n); }
constexpr int kMostNumbers = 1000;

Exported writeNew(const ExportJob &job, const QString &ending, const QByteArray &data)
{
    const QDir folder(job.folder);
    for (int n = 1; n <= kMostNumbers; ++n) {
        const QString path = folder.filePath(numbered(fileNameFor(job.name), n) + ending);
        const WriteResult result = createFile(path, data);
        if (result.status == WriteResult::Saved || result.status == WriteResult::Unchanged)
            return {path, {}};
        // Whatever else is there, even something that cannot be read, is left alone.
        if (result.status == WriteResult::Error && !QFileInfo(path).exists() && !QFileInfo(path).isSymLink())
            return {{}, result.error};
    }
    return {{}, tr("There are too many files with this name already.")};
}

Exported writeFolder(const ExportJob &job, const QByteArray &picture)
{
    QDir folder(job.folder);
    const QString name = fileNameFor(job.name);
    for (int n = 1; n <= kMostNumbers; ++n) {
        const QString path = folder.filePath(numbered(name, n));
        if (QFileInfo(path).exists() || QFileInfo(path).isSymLink())
            continue;
        if (!folder.mkdir(numbered(name, n)))
            return {{}, tr("Could not make a folder in %1.").arg(job.folder)};
        const QString drawing = QStringLiteral("drawing.png"), words = name + QStringLiteral(".md");
        const QByteArray text = markdownOf(job.notes) + "\n![drawing](" + drawing.toUtf8() + ")\n";
        for (const auto &[file, data] : {std::pair{drawing, picture}, {words, text}}) {
            if (const WriteResult result = createFile(path + u'/' + file, data); result.status != WriteResult::Saved) {
                // Only what was just made here; a folder with anything else in it stays.
                QFile::remove(path + u'/' + drawing);
                folder.rmdir(numbered(name, n));
                return {{}, result.error};
            }
        }
        return {path, {}};
    }
    return {{}, tr("There are too many files with this name already.")};
}

}

QString exportEnding(ExportWhat what, ExportFormat format)
{
    switch (format) {
    case ExportFormat::Pdf: return QStringLiteral(".pdf");
    case ExportFormat::Picture: return QStringLiteral(".png");
    case ExportFormat::Markdown: return what == ExportWhat::Both ? QString() : QStringLiteral(".md");
    case ExportFormat::PlainText: return QStringLiteral(".txt");
    case ExportFormat::Svg: return QStringLiteral(".svg");
    }
    return {};
}

QString fileNameFor(const QString &name)
{
    QString out;
    for (const QChar c : name)
        out += c.isNull() || c.category() == QChar::Other_Control || QStringLiteral("/\\:*?\"<>|").contains(c) ? u' ' : c;
    out = out.simplified();
    while (out.startsWith(u'.') || out.startsWith(u' ')) // a dot would hide it
        out.remove(0, 1);
    // File names are limited in bytes; leave room for a number and an ending.
    while (out.toUtf8().size() > 200)
        out.chop(out.back().isLowSurrogate() ? 2 : 1);
    while (out.endsWith(u'.') || out.endsWith(u' ')) // Windows drops them without a word
        out.chop(1);
    // Windows keeps these for devices, whatever follows a dot.
    static const QRegularExpression device(QStringLiteral("\\A(con|prn|aux|nul|conin\\$|conout\\$|(com|lpt)[0-9\u00b9\u00b2\u00b3]) *(\\.|\\z)"),
                                           QRegularExpression::CaseInsensitiveOption);
    if (const auto match = device.match(out); match.hasMatch())
        out.insert(match.capturedEnd(1), u'_');
    return out.isEmpty() ? QStringLiteral("page") : out;
}

Exported exportPage(const ExportJob &job)
{
    if (!QFileInfo(job.folder).isDir() && !(job.mayMakeFolder && QDir().mkpath(job.folder)))
        return {{}, tr("The folder %1 is not there.").arg(job.folder)};
    if (job.what != ExportWhat::Writing && job.elements.isEmpty())
        return {{}, tr("The whiteboard is empty.")};

    QString error;
    QByteArray data;
    switch (job.format) {
    case ExportFormat::Pdf:
        data = pdfOf(job, &error);
        break;
    case ExportFormat::Picture:
        data = pictureOf(job, &error);
        break;
    case ExportFormat::Markdown:
        if (job.what == ExportWhat::Both) {
            ExportJob drawing = job;
            drawing.what = ExportWhat::Drawing;
            data = pictureOf(drawing, &error);
            return error.isEmpty() ? writeFolder(job, data) : Exported{{}, error};
        }
        data = markdownOf(job.notes);
        break;
    case ExportFormat::PlainText:
        data = plainText(job.notes).toUtf8();
        break;
    case ExportFormat::Svg:
        data = svgOf(job.elements, job.drawing, job.paper, kAround, job.name);
        break;
    }
    return error.isEmpty() ? writeNew(job, exportEnding(job.what, job.format), data) : Exported{{}, error};
}

}
