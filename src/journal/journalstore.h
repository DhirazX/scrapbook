#pragma once
#include "common/safefile.h"
#include "common/settings.h"

#include <QDate>
#include <QList>

namespace scrapbook {

// Entries at <folder.entries>/yyyy-MM-dd/entry.md, backups in <folder.backups>/yyyy-MM-dd/.
class JournalStore
{
public:
    explicit JournalStore(DataFolder folder);

    struct Entry {
        ReadResult::Status status = ReadResult::Error; // Missing means an empty day
        QString text;
        QByteArray fingerprint;
        QString error;
    };
    // If folder.mustExist and it does not, loading and saving are Errors and create nothing.
    // Invalid UTF-8 is an Error, so a damaged file is never replaced by a mangled copy.
    Entry load(QDate date) const;

    // Whitespace-only text for a day with no file is Unchanged and creates nothing.
    WriteResult save(QDate date, const QString &text, const QByteArray &expected,
                     OnConflict onConflict = OnConflict::Refuse);

    // Puts text that is about to be discarded among the day's backups. "" or the reason.
    QString keepCopy(QDate date, const QString &text) const;

    // Days with a non-empty entry, oldest first. Ignores anything not named as a date.
    QList<QDate> dates() const;
    QString entryPath(QDate date) const;
    const DataFolder &folder() const { return m_folder; }

private:
    DataFolder m_folder;
};

}
