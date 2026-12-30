#include "common/safefile.h"

#include "common/platform.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>
#include <QTimeZone>

#include <algorithm>

namespace scrapbook {
namespace {

constexpr int kBackupsKept = 30;
constexpr auto kUserOnlyFile = QFile::ReadOwner | QFile::WriteOwner;

QByteArray fingerprintOf(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

bool makeDirs(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (info.isDir())
        return true;
    if (!info.dir().isRoot() && !makeDirs(info.path(), error))
        return false;
    // Someone else creating it in the meantime is fine.
    if (platform::makeDir(path) || QFileInfo(path).isDir())
        return true;
    *error = QStringLiteral("Could not create the folder %1").arg(path);
    return false;
}

// Backups are named <file>.<UTC time>-<counter>.bak, so names sort by time.
struct Backup {
    QString name;
    QDateTime time;
};

QList<Backup> listBackups(const QString &backupDir, const QString &fileName)
{
    const QRegularExpression pattern(
        QStringLiteral("\\A%1\\.(\\d{8}T\\d{9})Z-\\d{3}\\.bak\\z").arg(QRegularExpression::escape(fileName)));
    QList<Backup> found;
    const QStringList names = QDir(backupDir).entryList(QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDir::Name);
    for (const QString &name : names) {
        const auto match = pattern.match(name);
        if (!match.hasMatch())
            continue;
        QDateTime time = QDateTime::fromString(match.captured(1), QStringLiteral("yyyyMMdd'T'HHmmsszzz"));
        time.setTimeZone(QTimeZone::UTC);
        if (time.isValid())
            found.append({name, time});
    }
    std::ranges::sort(found, {}, &Backup::name);
    return found;
}

bool backedUpToday(const QList<Backup> &backups)
{
    const QDate today = QDate::currentDate();
    return std::ranges::any_of(backups, [&](const Backup &b) { return b.time.toLocalTime().date() == today; });
}

// Text is about to be cut, and today's backups hold much less than the file does now.
// Compared with the largest backup, so deleting bit by bit is caught at its start.
bool losesUnsavedGrowth(const QString &backupDir, const QList<Backup> &backups,
                        const QByteArray &old, const QByteArray &next)
{
    if (next.size() >= old.size())
        return false;
    const QDate today = QDate::currentDate();
    qint64 largest = 0;
    for (const Backup &b : backups) {
        if (b.time.toLocalTime().date() == today)
            largest = std::max(largest, QFileInfo(QDir(backupDir).filePath(b.name)).size());
    }
    const qint64 slack = next.trimmed().isEmpty() ? 0 : std::max<qint64>(64, largest / 4);
    return old.size() > largest + slack;
}

// The same, for one part of the contents.
bool losesUnsavedGrowth(const QString &backupDir, const QList<Backup> &backups,
                        const QByteArray &old, const QByteArray &next, Measure measure)
{
    const qint64 before = measure(old), after = measure(next);
    if (after >= before)
        return false;
    const QDate today = QDate::currentDate();
    qint64 largest = 0;
    for (const Backup &b : backups) {
        if (b.time.toLocalTime().date() == today)
            largest = std::max(largest, measure(readFile(QDir(backupDir).filePath(b.name)).data));
    }
    const qint64 slack = after == 0 ? 0 : std::max<qint64>(64, largest / 4);
    return before > largest + slack;
}

bool makeBackup(const QString &backupDir, const QString &fileName, const QByteArray &data, QString *error)
{
    if (!makeDirs(backupDir, error))
        return false;
    platform::NewFile file(QDir(backupDir).filePath(QStringLiteral(".backup-XXXXXX.tmp")));
    if (!file.write(data, error))
        return false;
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz"));
    for (int i = 0; i < 1000; ++i) {
        const QString name = QStringLiteral("%1.%2Z-%3.bak").arg(fileName, stamp).arg(i, 3, 10, QLatin1Char('0'));
        const QString target = QDir(backupDir).filePath(name);
        if (QFileInfo::exists(target))
            continue;
        if (file.putAt(target, error)) {
            platform::syncDir(backupDir);
            return true;
        }
        if (!QFileInfo::exists(target))
            break;
    }
    return false;
}

void pruneBackups(const QString &backupDir, const QString &fileName)
{
    const QList<Backup> backups = listBackups(backupDir, fileName);
    for (qsizetype i = 0; i < backups.size() - kBackupsKept; ++i)
        QFile::remove(QDir(backupDir).filePath(backups[i].name));
}

// Waits a little if another program is in the way of `path`, but no more than half a second in all.
bool waitWhileBusy(const QString &path, int *waited)
{
    constexpr int step = 25, most = 500;
    if (*waited >= most || !platform::isBusy(path))
        return false;
    QThread::msleep(step);
    *waited += step;
    return true;
}

WriteResult failure(const QString &error)
{
    return {WriteResult::Error, {}, error};
}

}

ReadResult readFile(const QString &path)
{
    const platform::FileState state = platform::stateOf(path);
    if (state.kind == platform::FileState::Missing)
        return {ReadResult::Missing, {}, {}, {}};
    if (state.kind == platform::FileState::Error)
        return {ReadResult::Error, {}, {}, QStringLiteral("Could not read %1: %2").arg(path, state.error)};
    if (state.kind != platform::FileState::Regular)
        return {ReadResult::Error, {}, {}, QStringLiteral("%1 is not a regular file").arg(path)};
    QFile file(path);
    for (int waited = 0; !file.open(QIODevice::ReadOnly);) {
        if (waitWhileBusy(path, &waited))
            continue;
        return {ReadResult::Error, {}, {}, QStringLiteral("Could not read %1: %2").arg(path, file.errorString())};
    }
    const QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return {ReadResult::Error, {}, {}, QStringLiteral("Could not read %1: %2").arg(path, file.errorString())};
    return {ReadResult::Ok, data, fingerprintOf(data), {}};
}

WriteResult writeFile(const QString &path, const QByteArray &data, const QByteArray &expected,
                      const QString &backupDir, OnConflict onConflict, const QList<Measure> &measures)
{
    const ReadResult current = readFile(path);
    if (current.status == ReadResult::Error)
        return failure(current.error);
    // Already holding exactly this, even if someone else wrote it.
    if (current.status == ReadResult::Ok && current.data == data)
        return {WriteResult::Unchanged, current.fingerprint, {}};
    const bool unexpected = current.fingerprint != expected;
    if (unexpected && onConflict == OnConflict::Refuse)
        return {WriteResult::Conflict, {}, QStringLiteral("%1 was changed by something else").arg(path)};

    QString error;
    const QFileInfo target(path);
    // An empty file holds nothing worth a backup slot.
    const QList<Backup> backups = listBackups(backupDir, target.fileName());
    if (!current.data.isEmpty()
        && (unexpected || !backedUpToday(backups) || losesUnsavedGrowth(backupDir, backups, current.data, data)
            || std::ranges::any_of(measures, [&](Measure measure) {
                   return losesUnsavedGrowth(backupDir, backups, current.data, data, measure);
               }))
        && !makeBackup(backupDir, target.fileName(), current.data, &error)) {
        return failure(QStringLiteral("Not saved, because the old version could not be backed up: %1").arg(error));
    }
    if (!makeDirs(target.path(), &error))
        return failure(error);

    const auto couldNotSave = [&](const QString &why) {
        return failure(QStringLiteral("Could not save %1: %2").arg(path, why));
    };
    for (int waited = 0;;) {
        // QSaveFile follows symlinks, so a linked entry stays a link.
        QSaveFile file(path);
        file.setDirectWriteFallback(false);
        if (!file.open(QIODevice::WriteOnly))
            return couldNotSave(file.errorString());
        if (current.status == ReadResult::Missing)
            file.setPermissions(kUserOnlyFile);
        if (file.write(data) != data.size())
            return couldNotSave(file.errorString());
        if (!platform::syncToDisk(file, &error))
            return couldNotSave(error);

        // Backing up and writing took time, so look once more just before replacing.
        const ReadResult latest = readFile(path);
        if (latest.status == ReadResult::Error)
            return failure(latest.error);
        if (latest.fingerprint != current.fingerprint)
            return {WriteResult::Conflict, {}, QStringLiteral("%1 was changed by something else").arg(path)};
        if (file.commit())
            break;
        if (!waitWhileBusy(path, &waited)) // nothing was replaced, so it can be tried again
            return couldNotSave(file.errorString());
    }
    const QString realPath = QFileInfo(path).canonicalPath();
    platform::syncDir(realPath.isEmpty() ? target.path() : realPath);
    pruneBackups(backupDir, target.fileName());
    return {WriteResult::Saved, fingerprintOf(data), {}};
}

WriteResult createFile(const QString &path, const QByteArray &data)
{
    const QFileInfo target(path);
    const auto couldNotSave = [&](const QString &why) {
        return failure(QStringLiteral("Could not save %1: %2").arg(path, why));
    };
    // What is there already, if anything.
    const auto existing = [&]() -> WriteResult {
        const ReadResult there = readFile(path);
        if (there.status == ReadResult::Error)
            return failure(there.error);
        if (there.status == ReadResult::Ok && there.data == data)
            return {WriteResult::Unchanged, there.fingerprint, {}};
        return {WriteResult::Conflict, {}, QStringLiteral("%1 already exists and is different").arg(path)};
    };
    if (target.exists() || target.isSymLink())
        return existing();

    QString error;
    const bool newFolder = !QFileInfo(target.path()).isDir();
    if (!makeDirs(target.path(), &error))
        return failure(error);
    if (newFolder)
        platform::syncDir(QFileInfo(target.path()).path());
    platform::NewFile file(target.dir().filePath(QStringLiteral(".new-XXXXXX.tmp")));
    if (!file.write(data, &error))
        return couldNotSave(error);
    if (!file.putAt(path, &error)) // refuses to replace an existing file
        return QFileInfo::exists(path) || QFileInfo(path).isSymLink() ? existing() : couldNotSave(error);
    platform::syncDir(target.path());
    return {WriteResult::Saved, fingerprintOf(data), {}};
}

QString keepCopy(const QString &path, const QByteArray &data, const QString &backupDir)
{
    QString error;
    const QString name = QFileInfo(path).fileName();
    if (!data.trimmed().isEmpty() && !makeBackup(backupDir, name, data, &error))
        return error.isEmpty() ? QStringLiteral("unknown error") : error;
    pruneBackups(backupDir, name);
    return {};
}

}
