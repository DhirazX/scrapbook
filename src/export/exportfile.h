#pragma once
#include "export/drawing.h"
#include "export/writing.h"

#include <QString>

// Copies of a page for other programs. Nothing that exists is ever replaced.
namespace scrapbook {

enum class ExportWhat { Writing, Both, Drawing };
enum class ExportFormat { Pdf, Picture, Markdown, PlainText, Svg };

struct ExportJob {
    ExportWhat what = ExportWhat::Both;
    ExportFormat format = ExportFormat::Pdf;
    QString name;   // of the file, without an ending
    QString folder; // absolute; made if `mayMakeFolder`
    bool mayMakeFolder = false;
    QString notes;
    QList<Element> elements;
    WritingLook writing;
    DrawingLook drawing;
    QColor paper;   // invalid: none
    QColor rule;    // of the lines on it; invalid: none
};
struct Exported {
    QString path;  // of the file, or the folder for Markdown with a drawing
    QString error; // for the user; then nothing was made
};

// ".pdf" and so on; "" where the result is a folder.
QString exportEnding(ExportWhat what, ExportFormat format);
// A name that any file system takes; never empty.
QString fileNameFor(const QString &name);
// Takes a while; meant for another thread.
Exported exportPage(const ExportJob &job);

}
