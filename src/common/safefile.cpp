#include "common/safefile.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryFile>
#include <QTimeZone>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace scrapbook {
namespace {

constexpr int kBackupsKept = 30;
constexpr auto kUserOnlyDir = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;
constexpr auto kUserOnlyFile = QFile::ReadOwner | QFile::WriteOwner;

QString systemError(int code)
{
    return QString::fromLocal8Bit(std::strerror(code));
}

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
    if (QDir().mkdir(path, kUserOnlyDir) || QFileInfo(path).isDir())
        return true;
    *error = QStringLiteral("Could not create the folder %1").arg(path);
    return false;
}

// Pushes an open file's contents to the disk itself.
bool syncToDisk(QFileDevice &file, QString *error)
{
    if (!file.flush()) {
        *error = file.errorString();
        return false;
    }
    // Some filesystems do not support fsync; that is not a failed write.
    if (::fsync(file.handle()) != 0 && errno != EINVAL && errno != ENOTSUP) {
        *error = systemError(errno);
        return false;
    }
    return true;
}

// Makes a rename inside the folder survive a power cut. Best effort.
void syncDir(const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return;
    ::fsync(fd);
    ::close(fd);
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
    // Written under a temporary name first, so a crash cannot leave half a backup.
    QTemporaryFile file(QDir(backupDir).filePath(QStringLiteral(".backup-XXXXXX.tmp")));
    if (!file.open() || file.write(data) != data.size()) {
        *error = file.errorString();
        return false;
    }
    if (!syncToDisk(file, error))
        return false;
    const QString stamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd'T'HHmmsszzz"));
    for (int i = 0; i < 1000; ++i) {
        const QString name = QStringLiteral("%1.%2Z-%3.bak").arg(fileName, stamp).arg(i, 3, 10, QLatin1Char('0'));
        const QString target = QDir(backupDir).filePath(name);
        if (QFileInfo::exists(target))
            continue;
        // rename() refuses to replace an existing file.
        if (file.rename(target)) {
            file.setAutoRemove(false);
            syncDir(backupDir);
            return true;
        }
        if (!QFileInfo::exists(target))
            break;
    }
    *error = file.errorString();
    return false;
}

void pruneBackups(const QString &backupDir, const QString &fileName)
{
    const QList<Backup> backups = listBackups(backupDir, fileName);
    for (qsizetype i = 0; i < backups.size() - kBackupsKept; ++i)
        QFile::remove(QDir(backupDir).filePath(backups[i].name));
}

WriteResult failure(const QString &error)
{
    return {WriteResult::Error, {}, error};
}

}

ReadResult readFile(const QString &path)
{
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) != 0) {
        if (errno == ENOENT)
            return {ReadResult::Missing, {}, {}, {}};
        return {ReadResult::Error, {}, {}, QStringLiteral("Could not read %1: %2").arg(path, systemError(errno))};
    }
    if (!S_ISREG(info.st_mode))
        return {ReadResult::Error, {}, {}, QStringLiteral("%1 is not a regular file").arg(path)};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {ReadResult::Error, {}, {}, QStringLiteral("Could not read %1: %2").arg(path, file.errorString())};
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

    // QSaveFile follows symlinks, so a linked entry stays a link.
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    const auto couldNotSave = [&](const QString &why) {
        return failure(QStringLiteral("Could not save %1: %2").arg(path, why));
    };
    if (!file.open(QIODevice::WriteOnly))
        return couldNotSave(file.errorString());
    if (current.status == ReadResult::Missing)
        file.setPermissions(kUserOnlyFile);
    if (file.write(data) != data.size())
        return couldNotSave(file.errorString());
    if (!syncToDisk(file, &error))
        return couldNotSave(error);

    // Backing up and writing took time, so look once more just before replacing.
    const ReadResult latest = readFile(path);
    if (latest.status == ReadResult::Error)
        return failure(latest.error);
    if (latest.fingerprint != current.fingerprint)
        return {WriteResult::Conflict, {}, QStringLiteral("%1 was changed by something else").arg(path)};
    if (!file.commit())
        return couldNotSave(file.errorString());
    const QString realPath = QFileInfo(path).canonicalPath();
    syncDir(realPath.isEmpty() ? target.path() : realPath);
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
        syncDir(QFileInfo(target.path()).path());
    QTemporaryFile file(target.dir().filePath(QStringLiteral(".new-XXXXXX.tmp")));
    if (!file.open() || file.write(data) != data.size())
        return couldNotSave(file.errorString());
    if (!syncToDisk(file, &error))
        return couldNotSave(error);
    if (!file.rename(path)) { // refuses to replace an existing file
        const QString why = file.errorString();
        return QFileInfo::exists(path) || QFileInfo(path).isSymLink() ? existing() : couldNotSave(why);
    }
    file.setAutoRemove(false);
    syncDir(target.path());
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
