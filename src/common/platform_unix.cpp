#include "common/platform.h"

#include <QDir>
#include <QFile>
#include <QTemporaryFile>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace scrapbook::platform {
namespace {

QString systemError(int code)
{
    return QString::fromLocal8Bit(std::strerror(code));
}

int syncFd(int fd)
{
#ifdef Q_OS_MACOS
    // fsync alone leaves it in the memory of the disk there, which a power cut empties.
    if (::fcntl(fd, F_FULLFSYNC) != -1)
        return 0;
#endif
    return ::fsync(fd);
}

}

FileState stateOf(const QString &path)
{
    struct stat info{};
    if (::stat(QFile::encodeName(path).constData(), &info) != 0) {
        if (errno == ENOENT)
            return {FileState::Missing, {}};
        return {FileState::Error, systemError(errno)};
    }
    return {S_ISREG(info.st_mode) ? FileState::Regular : FileState::Other, {}};
}

bool makeDir(const QString &path)
{
    return QDir().mkdir(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

bool syncToDisk(QFileDevice &file, QString *error)
{
    if (!file.flush()) {
        *error = file.errorString();
        return false;
    }
    // Some filesystems do not support fsync; that is not a failed write.
    if (syncFd(file.handle()) != 0 && errno != EINVAL && errno != ENOTSUP) {
        *error = systemError(errno);
        return false;
    }
    return true;
}

void syncDir(const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return;
    syncFd(fd);
    ::close(fd);
}

NewFile::NewFile(const QString &pattern) : m_file(std::make_unique<QTemporaryFile>(pattern)) {}
NewFile::~NewFile() = default;

bool NewFile::write(const QByteArray &data, QString *error)
{
    if (!m_file->open() || m_file->write(data) != data.size()) {
        *error = m_file->errorString();
        return false;
    }
    return syncToDisk(*m_file, error);
}

bool NewFile::putAt(const QString &target, QString *error)
{
    if (!m_file->rename(target)) { // refuses to replace an existing file
        *error = m_file->errorString();
        return false;
    }
    m_file->setAutoRemove(false);
    return true;
}

bool isBusy(const QString &) { return false; }

}
