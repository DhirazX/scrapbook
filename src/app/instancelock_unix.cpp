#include "app/instancelock.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace scrapbook {
namespace {

// The file itself stays: deleting it would let two processes lock two different files.
class LockHolder : public QObject
{
public:
    LockHolder(int fd, QObject *parent) : QObject(parent), m_fd(fd) {}
    ~LockHolder() override { ::close(m_fd); }

private:
    Q_DISABLE_COPY_MOVE(LockHolder)
    int m_fd;
};

}

QString instanceFolder()
{
#ifdef Q_OS_MACOS
    if (const QString chosen = qEnvironmentVariable("XDG_RUNTIME_DIR"); !chosen.isEmpty()) // for tests
        return chosen;
    // Kept until the program ends, unlike what is in the temporary folder.
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/scrapbook");
    // A socket's whole path has to fit in 104 bytes, of which its name takes 32.
    if (QFile::encodeName(folder).size() < 70 && QDir().mkpath(folder))
        return folder;
    return QDir::tempPath(); // also the user's own
#else
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
#endif
}

LockResult takeInstanceLock(const QString &name, QObject *owner, QString *error)
{
    const QByteArray path = QFile::encodeName(name + QStringLiteral(".lock"));
    const int fd = ::open(path.constData(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return LockResult::Failed;
    }
    int result = 0;
    do {
        result = ::flock(fd, LOCK_EX | LOCK_NB);
    } while (result != 0 && errno == EINTR);
    if (result != 0) {
        const int code = errno;
        ::close(fd);
        if (code == EWOULDBLOCK)
            return LockResult::Taken;
        *error = QString::fromLocal8Bit(std::strerror(code));
        return LockResult::Failed;
    }
    new LockHolder(fd, owner);
    return LockResult::Held;
}

QString instanceSocket(const QString &name) { return name + QStringLiteral(".sock"); }

void allowOthersForward() {} // on Wayland the launcher's token does this, and macOS starts no second one

}
