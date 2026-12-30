#include "app/singleinstance.h"

#include "app/instancelock.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDebug>
#include <QDir>
#include <QLocalSocket>
#include <QThread>

namespace scrapbook {
namespace {

constexpr int kNotifyTimeoutMs = 1000;
constexpr qsizetype kMaxMessage = 4 * 4096; // the longest path fits, also percent-encoded
const QByteArray kHello = QByteArrayLiteral("activate ");

void askToComeForward(const QString &socketPath, const QByteArray &command)
{
    QByteArray token = qgetenv("XDG_ACTIVATION_TOKEN");
    if (token.contains('\n') || token.contains('\t') || token.size() > 2048)
        token.clear();

    allowOthersForward();
    // The first instance may hold the lock but not be listening yet, so retry briefly.
    const QDeadlineTimer deadline(kNotifyTimeoutMs);
    do {
        QLocalSocket socket;
        #ifdef Q_OS_WIN
        socket.connectToServer(socketPath, QIODevice::ReadWrite); // reading is how the end is noticed
#else
        socket.connectToServer(socketPath, QIODevice::WriteOnly);
#endif
        if (socket.waitForConnected(int(deadline.remainingTime()))) {
            socket.write(kHello + token + '\t' + command + '\n');
            // Only waits for the kernel to take it, so a frozen first instance is fine.
            while (socket.bytesToWrite() > 0
                   && socket.waitForBytesWritten(int(deadline.remainingTime()))) {
            }
#ifdef Q_OS_WIN
            // What is in a pipe is lost with the sender, so stay until it was read.
            if (socket.state() == QLocalSocket::ConnectedState)
                socket.waitForDisconnected(int(deadline.remainingTime()));
#endif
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
    m_name = QDir(instanceFolder())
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

    const QString socketPath = instanceSocket(m_name);
    QString error;
    switch (takeInstanceLock(m_name, this, &error)) {
    case LockResult::Taken:
        askToComeForward(socketPath, command);
        return false;
    case LockResult::Failed:
        // Better to start than to lock someone out of their journal: saving still
        // refuses to overwrite changes made elsewhere.
        qWarning() << "Cannot check for another scrapbook window:" << error;
        return true;
    case LockResult::Held:
        break;
    }

    // Holding the lock proves any socket here was left by a process that is gone.
    QLocalServer::removeServer(socketPath);
    if (!m_server.listen(socketPath))
        qWarning() << "Other launches cannot reach this window:" << m_server.errorString();
    return true;
}

}
