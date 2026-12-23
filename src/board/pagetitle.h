#pragma once
#include <QDateTime>
#include <QString>

// A page's name is also the first line of its notes, as "# Name".
namespace scrapbook {

// The name that the first line gives, without other Markdown signs; "" if it is no title.
QString titleOf(const QString &notes);
// `notes` with their title line, if any, replaced by `name`, or put above them.
QString withTitle(const QString &notes, const QString &name);
// Notes and name of a page made to agree, for pages from before there were titles or
// changed by another program. Nothing that was written is dropped.
struct Titled {
    QString name;
    QString notes;
    qsizetype added = 0; // how much further on the original notes now begin
};
Titled titled(const QString &name, const QString &notes);

// What a page is called until it is named: when it was begun, such as "Wednesday evening".
QString automaticName(const QDateTime &when);
// Whether a name is one of these, or of the dates used before.
bool isAutomatic(const QString &name);

}
