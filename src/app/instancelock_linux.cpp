#include "app/instancelock.h"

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

QString instanceFolder() { return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation); }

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

void allowOthersForward() {} // on Wayland the launcher's token does this

}
