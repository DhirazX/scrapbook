#pragma once
#include <QFont>
#include <QGuiApplication>
#include <QTextDocument>
#include <QTextOption>

namespace scrapbook {

// Text on a board is laid out at this pixel size and then scaled, here and in
// BoardCanvasView.qml, so all always break and space it identically.
constexpr int kTextBase = 32;

inline void layOut(QTextDocument &doc, const QString &text, const QString &family)
{
    doc.setUndoRedoEnabled(false);
    doc.setDocumentMargin(0);
    QFont font = family.isEmpty() ? QGuiApplication::font() : QFont(family);
    font.setPixelSize(kTextBase);
    doc.setDefaultFont(font);
    QTextOption option;
    option.setWrapMode(QTextOption::NoWrap);
    option.setUseDesignMetrics(true);
    doc.setDefaultTextOption(option);
    doc.setPlainText(text);
}

}
