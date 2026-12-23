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
// The old file is first copied into `backupDir` before the day's first change, before
// an Overwrite of unexpected contents, and before text is cut from a file that has
// grown well past today's backups. If that copy fails, nothing is written.
// Keeps the newest 30 copies.
WriteResult writeFile(const QString &path, const QByteArray &data, const QByteArray &expected,
                      const QString &backupDir, OnConflict onConflict = OnConflict::Refuse);

// Puts `data` among the backups of `path` without touching `path`. Returns "" or the reason.
QString keepCopy(const QString &path, const QByteArray &data, const QString &backupDir);

}
