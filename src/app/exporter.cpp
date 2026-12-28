#include "app/exporter.h"

#include "app/qmltypes.h"

#include <QtConcurrentRun>

namespace scrapbook {

Exporter::Exporter(QObject *parent) : QObject(parent)
{
    connect(&m_watcher, &QFutureWatcherBase::finished, this, [this] {
        m_exported = m_watcher.result();
        emit busyChanged();
    });
}

Exporter::~Exporter()
{
    m_watcher.waitForFinished();
}

void Exporter::forget()
{
    if (busy())
        return;
    m_exported = {};
    emit busyChanged();
}

void Exporter::start(What what, Format format, bool onPaper, const QString &name, const QString &notes,
                     BoardDocument *drawing, const QString &pictureFolder)
{
    if (busy())
        return;
    m_exported = {};
    ExportJob job;
    job.what = ExportWhat(what);
    job.format = ExportFormat(format);
    job.name = name;
    job.folder = sharedSettings()->exportFolder();
    job.mayMakeFolder = sharedSettings()->exportFolderIsDefault();
    job.notes = notes;
    if (drawing && what != Writing)
        job.elements = drawing->elementsWithDraft();
    const QColor ink = m_palette.value(0, Qt::black);
    job.writing = {m_family, m_textSize, ink, m_faint, m_accent};
    job.drawing = {m_palette, m_drawingFamily, pictureFolder};
    if (onPaper) {
        job.paper = m_paper;
        job.rule = m_rule;
    }
    m_watcher.setFuture(QtConcurrent::run(exportPage, job));
    emit busyChanged();
}

}
