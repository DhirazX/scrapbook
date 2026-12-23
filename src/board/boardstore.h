#pragma once
#include "board/element.h"
#include "common/safefile.h"
#include "common/settings.h"

#include <QDateTime>
#include <QMap>

namespace scrapbook {

// The text of [[links]] in notes, and the id of the page each one leads to.
using PageLinks = QMap<QString, QString>;

struct Board {
    QString id; // file name without .json
    QString name;
    QList<Element> elements;
    QString notes = {}; // Markdown, written beside the drawing
    PageLinks links = {}; // those that were picked; without an entry, a link goes by name
    bool isBlank() const { return elements.isEmpty() && notes.trimmed().isEmpty(); }
};

// A page: a drawing with notes beside it.
// Boards at <folder.entries>/<id>.json, backups in <folder.backups>/.
// The same guarantees as JournalStore, through safefile.h.
class BoardStore
{
public:
    explicit BoardStore(DataFolder folder);

    struct Loaded {
        ReadResult::Status status = ReadResult::Error;
        Board board;
        QByteArray fingerprint;
        QString error;
    };
    // A file that is not valid, has a newer version, or holds any element or field we
    // would drop on saving is an Error: it must never be replaced by a poorer copy.
    Loaded load(const QString &id) const;
    WriteResult save(const Board &board, const QByteArray &expected,
                     OnConflict onConflict = OnConflict::Refuse);
    QString keepCopy(const Board &board) const;

    struct Info {
        QString id;
        QString name;       // falls back to the file name for one that cannot be read
        QDateTime modified;
        bool readable = true;
        QString beginning; // of the notes below the title: the first line with words, without signs
        QList<std::pair<QString, QString>> links; // to other pages: text, and id if known
        // When it was made, as "yyyyMMdd-HHmmss..."; sorts by time.
        QString made() const;
    };
    QList<Info> list() const; // newest first
    // Moves the file to the system trash, never deletes. "" or the reason.
    QString trash(const QString &id);

    static QString newId();
    const DataFolder &folder() const { return m_folder; }

private:
    DataFolder m_folder;
};

}
