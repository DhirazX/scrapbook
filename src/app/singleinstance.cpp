#include "app/singleinstance.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace scrapbook {
namespace {

constexpr int kNotifyTimeoutMs = 1000;
constexpr qsizetype kMaxMessage = 4 * 4096; // the longest path fits, also percent-encoded
const QByteArray kHello = QByteArrayLiteral("activate ");

// Holds the lock for as long as the instance lives. The kernel drops it when the
// process ends for any reason, so it can never go stale. The file itself stays:
// deleting it would let two processes lock two different files.
class LockHolder : public QObject
{
public:
    LockHolder(int fd, QObject *parent) : QObject(parent), m_fd(fd) {}
    ~LockHolder() override { ::close(m_fd); }

private:
    Q_DISABLE_COPY_MOVE(LockHolder)
    int m_fd;
};

void askToComeForward(const QString &socketPath, const QByteArray &command)
{
    QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN");
    if (token.contains('\n') || token.contains('\t') || token.size() > 2048)
        token.clear();

    // The first instance may hold the lock but not be listening yet, so retry briefly.
    const QDeadlineTimer deadline(kNotifyTimeoutMs);
    do {
        QLocalSocket socket;
        socket.connectToServer(socketPath, QIODevice::WriteOnly);
        if (socket.waitForConnected(int(deadline.remainingTime()))) {
            socket.write(kHello + token + '\t' + command + '\n');
            // Only waits for the kernel to take it, so a frozen first instance is fine.
            while (socket.bytesToWrite() > 0
                   && socket.waitForBytesWritten(int(deadline.remainingTime()))) {
            }
            return;
        }
        QThread::msleep(20);
    } while (!deadline.hasExpired());
    qWarning() << "scrapbook is already running but did not answer";
}

}

SingleInstance::SingleInstance(const QString &key, QObject *parent) : QObject(parent)
{
    const QByteArray hash =
        QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex().first(16);
    m_name = QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation))
                 .filePath(QStringLiteral("scrapbook-") + QString::fromLatin1(hash));

    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            const auto read = [this, socket] {
                if (socket->canReadLine()) {
                    const QByteArray line = socket->readLine().chopped(1);
                    socket->disconnect(this);
                    socket->abort();
                    socket->deleteLater();
                    if (line.startsWith(kHello)) {
                        const QList<QByteArray> parts = line.sliced(kHello.size()).split('\t');
                        emit activationRequested(parts.first(), parts.value(1));
                    }
                } else if (socket->bytesAvailable() > kMaxMessage) {
                    socket->abort();
                    socket->deleteLater();
                }
            };
            connect(socket, &QLocalSocket::readyRead, this, read);
            read();
        }
    });
}

bool SingleInstance::claim(const QByteArray &command)
{
    if (m_server.isListening())
        return true;

    const QByteArray lockPath = QFile::encodeName(m_name + QStringLiteral(".lock"));
    const QString socketPath = m_name + QStringLiteral(".sock");

    const int fd = ::open(lockPath.constData(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        // Better to start than to lock someone out of their journal: saving still
        // refuses to overwrite changes made elsewhere.
        qWarning() << "Cannot check for another scrapbook window:" << std::strerror(errno);
        return true;
    }
    int result = 0;
    do {
        result = ::flock(fd, LOCK_EX | LOCK_NB);
    } while (result != 0 && errno == EINTR);
    if (result != 0) {
        const int error = errno;
        ::close(fd);
        if (error == EWOULDBLOCK) {
            askToComeForward(socketPath, command);
            return false;
        }
        qWarning() << "Cannot check for another scrapbook window:" << std::strerror(error);
        return true;
    }
    new LockHolder(fd, this);

    // Holding the lock proves any socket here was left by a process that is gone.
    QLocalServer::removeServer(socketPath);
    if (!m_server.listen(socketPath))
        qWarning() << "Other launches cannot reach this window:" << m_server.errorString();
    return true;
}

}
