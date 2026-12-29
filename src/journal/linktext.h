#pragma once
#include <QList>
#include <QString>
#include <QUrl>

// Links between pages and to the web, as they are written, "[[Page name]]". Where they lead is not known here.
namespace scrapbook {

struct LinkSpan {
    qsizetype start = 0;  // of the name, after the opening brackets
    qsizetype length = 0; // of the name as written
    QString text;         // the name, without needless spaces
    qsizetype outerStart() const { return start - 2; }
    qsizetype outerEnd() const { return start + length + 2; }
};
// In order. What stands in code is no link.
QList<LinkSpan> linksInLine(const QString &line);
QList<LinkSpan> linksIn(const QString &text);

// To the web: "[words](address)", or an address by itself.
struct WebSpan {
    qsizetype start = 0; // all of it
    qsizetype end = 0;
    qsizetype from = 0;  // the part that is shown
    qsizetype to = 0;
    QUrl url;            // only http, https and mailto
    bool bare() const { return start == from; }
};
// In order. What stands in code is no link.
QList<WebSpan> webLinksInLine(const QString &line);

// A page name as it can stand between the brackets: without any of its own, or code signs.
QString linkText(const QString &pageName);

}
