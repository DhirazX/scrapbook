#pragma once
#include "common/safefile.h"

#include <QDate>
#include <QList>

namespace scrapbook {

// Entries at <root>/journal/yyyy-MM-dd/entry.md, backups under <root>/.backups/journal/.
class JournalStore
{
public:
    explicit JournalStore(QString root);

    struct Entry {
        ReadResult::Status status = ReadResult::Error; // Missing means an empty day
        QString text;
        QByteArray fingerprint;
        QString error;
    };
    // Invalid UTF-8 is an Error, so a damaged file is never replaced by a mangled copy.
    Entry load(QDate date) const;

    // Whitespace-only text for a day with no file is Unchanged and creates nothing.
    WriteResult save(QDate date, const QString &text, const QByteArray &expected,
                     OnConflict onConflict = OnConflict::Refuse);

    // Days with a non-empty entry, oldest first. Ignores anything not named as a date.
    QList<QDate> dates() const;
    QString entryPath(QDate date) const;
    QString root() const { return m_root; }

private:
    QString m_root;
};

}
