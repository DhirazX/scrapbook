#pragma once
#include <QByteArray>
#include <QString>

// Reading and replacing files without ever losing the previous contents.
// Shared by the journal now and boards later.
namespace scrapbook {

struct ReadResult {
    enum Status { Ok, Missing, Error };
    Status status = Error;
    QByteArray data;
    QByteArray fingerprint; // identifies these exact contents; empty when Missing
    QString error;          // readable message when Error
};
ReadResult readFile(const QString &path);

struct WriteResult {
    enum Status { Saved, Unchanged, Conflict, Error };
    Status status = Error;
    QByteArray fingerprint; // of what is now on disk, for Saved and Unchanged
    QString error;
};

enum class OnConflict { Refuse, Overwrite };

// Atomically replaces `path`. `expected` is the fingerprint from the last read or
// write (empty = the file should not exist); if the disk differs, it is a Conflict.
// Before the first change to a file each day, and before every Overwrite of
// unexpected contents, the old file is copied into `backupDir`. If that copy
// fails, nothing is written. Keeps the newest 14 copies.
WriteResult writeFile(const QString &path, const QByteArray &data, const QByteArray &expected,
                      const QString &backupDir, OnConflict onConflict = OnConflict::Refuse);

}
