#pragma once
#include "common/safefile.h"

#include <QString>

// Text files that belong to the user, somewhere on the computer. They keep the way they were
// written: line ends, byte order mark, and a last line with or without an end.
namespace scrapbook {

struct TextShape {
    bool mark = false; // begins with a UTF-8 byte order mark
    bool crlf = false; // lines end as on Windows
    bool operator==(const TextShape &) const = default;
};

struct TextFile {
    ReadResult::Status status = ReadResult::Error;
    QString text; // lines end in \n
    TextShape shape;
    QByteArray fingerprint;
    QString error;
};

// Larger ones are refused: the editor lays out all of the text.
constexpr qint64 kLargestTextFile = 2 * 1024 * 1024;

// An Error for anything that is not wholly UTF-8 text, since saving would damage it.
TextFile readTextFile(const QString &path);
QByteArray encodeText(const QString &text, const TextShape &shape);
bool isMarkdownFile(const QString &path); // by its name

}
