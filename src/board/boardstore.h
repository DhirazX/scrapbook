#pragma once
#include "board/element.h"
#include "common/safefile.h"
#include "common/settings.h"

#include <QDateTime>

namespace scrapbook {

struct Board {
    QString id; // file name without .json
    QString name;
    QList<Element> elements;
};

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
