#include "app/instancelock.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <qt_windows.h>

namespace scrapbook {
namespace {

class LockHolder : public QObject
{
public:
    LockHolder(HANDLE file, QObject *parent) : QObject(parent), m_file(file) {}
    ~LockHolder() override { ::CloseHandle(m_file); }

private:
    Q_DISABLE_COPY_MOVE(LockHolder)
    HANDLE m_file;
};

}

QString instanceFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/scrapbook");
}

// A file in the user's own folder that nobody else may open meanwhile.
LockResult takeInstanceLock(const QString &name, QObject *owner, QString *error)
{
    QDir().mkpath(QFileInfo(name).path());
    const QString path = QDir::toNativeSeparators(name + QStringLiteral(".lock"));
    const HANDLE file = ::CreateFileW(reinterpret_cast<const wchar_t *>(path.utf16()), GENERIC_READ | GENERIC_WRITE,
                                      0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD code = ::GetLastError();
        if (code == ERROR_SHARING_VIOLATION)
            return LockResult::Taken;
        *error = qt_error_string(int(code));
        return LockResult::Failed;
    }
    new LockHolder(file, owner);
    return LockResult::Held;
}

// Pipe names are shared by everyone on the computer, so the user's folder is part of it.
QString instanceSocket(const QString &name)
{
    const QByteArray hash = QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex().first(24);
    return QStringLiteral("scrapbook-") + QString::fromLatin1(hash);
}

void allowOthersForward() { ::AllowSetForegroundWindow(ASFW_ANY); }

}
