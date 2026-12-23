#include "journal/journalstore.h"

#include <QDir>
#include <QFileInfo>
#include <QStringDecoder>

#include <algorithm>

namespace scrapbook {
namespace {

const QString kDateFormat = QStringLiteral("yyyy-MM-dd");

bool isBlank(QStringView text)
{
    return std::ranges::all_of(text, [](QChar c) { return c.isSpace(); });
}

// "" if the folder can be used, else why not.
QString problemWith(const DataFolder &folder)
{
    if (!folder.mustExist || QFileInfo(folder.entries).isDir())
        return {};
    return QStringLiteral("The journal folder %1 is missing. If it is on another drive, connect it and try again.")
        .arg(folder.entries);
}

}

JournalStore::JournalStore(DataFolder folder) : m_folder(std::move(folder)) {}

QString JournalStore::entryPath(QDate date) const
{
    return QStringLiteral("%1/%2/entry.md").arg(m_folder.entries, date.toString(kDateFormat));
}

JournalStore::Entry JournalStore::load(QDate date) const
{
    if (!date.isValid())
        return {ReadResult::Error, {}, {}, QStringLiteral("Not a valid date")};
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return {ReadResult::Error, {}, {}, problem};
    const QString path = entryPath(date);
    const ReadResult file = readFile(path);
    if (file.status != ReadResult::Ok)
        return {file.status, {}, {}, file.error};
    // Stateless, so a character cut off at the end of the file counts as an error.
    QStringDecoder decode(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decode(file.data);
    if (decode.hasError())
        return {ReadResult::Error, {}, {}, QStringLiteral("%1 is damaged or is not UTF-8 text").arg(path)};
    return {ReadResult::Ok, text, file.fingerprint, {}};
}

WriteResult JournalStore::save(QDate date, const QString &text, const QByteArray &expected,
                               OnConflict onConflict)
{
    if (!date.isValid())
        return {WriteResult::Error, {}, QStringLiteral("Not a valid date")};
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return {WriteResult::Error, {}, problem};
    const QString path = entryPath(date);
    if (isBlank(text) && readFile(path).status == ReadResult::Missing)
        return {WriteResult::Unchanged, {}, {}};
    const QString backups = QStringLiteral("%1/%2").arg(m_folder.backups, date.toString(kDateFormat));
    return writeFile(path, text.toUtf8(), expected, backups, onConflict);
}

QString JournalStore::keepCopy(QDate date, const QString &text) const
{
    if (const QString problem = problemWith(m_folder); !problem.isEmpty())
        return problem;
    return scrapbook::keepCopy(entryPath(date), text.toUtf8(),
                               QStringLiteral("%1/%2").arg(m_folder.backups, date.toString(kDateFormat)));
}

QList<QDate> JournalStore::dates() const
{
    QList<QDate> found;
    const QStringList names = QDir(m_folder.entries).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : names) {
        const QDate date = QDate::fromString(name, kDateFormat);
        if (!date.isValid() || date.toString(kDateFormat) != name)
            continue;
        const QFileInfo entry(entryPath(date));
        if (!entry.isFile() || entry.size() == 0)
            continue;
        // Only tiny files can plausibly be a cleared entry; do not read the rest.
        if (entry.size() < 64) {
            const Entry loaded = load(date);
            if (loaded.status == ReadResult::Ok && isBlank(loaded.text))
                continue;
        }
        found.append(date);
    }
    std::ranges::sort(found);
    return found;
}

}
