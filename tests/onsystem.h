#pragma once
// What the tests need from the system, for each one.
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <aclapi.h>
#undef near // old names of theirs, which tests may want
#undef far
#undef small
#include <vector>
#else
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace onsystem {

// Root may do anything, so taking rights away proves nothing.
inline bool rightsCount()
{
#ifdef Q_OS_WIN
    return true;
#else
    return ::geteuid() != 0;
#endif
}

// Takes away the right to change a file or folder, or all rights, until it goes out of scope.
class Closed
{
public:
    enum What { ToWriting, Entirely };
    explicit Closed(const QString &path, What what = ToWriting) : m_path(path)
    {
#ifdef Q_OS_WIN
        std::wstring name = QDir::toNativeSeparators(path).toStdWString();
        // Kept open, or the rights could not be given back.
        m_handle = ::CreateFileW(name.c_str(), READ_CONTROL | WRITE_DAC, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        ::GetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr, nullptr, &m_before);
        HANDLE token = nullptr;
        ::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token);
        DWORD size = 0;
        ::GetTokenInformation(token, TokenUser, nullptr, 0, &size);
        std::vector<char> user(size);
        ::GetTokenInformation(token, TokenUser, user.data(), size, &size);
        ::CloseHandle(token);
        EXPLICIT_ACCESSW access{};
        access.grfAccessPermissions = READ_CONTROL | WRITE_DAC | (what == Entirely ? 0 : FILE_GENERIC_READ | FILE_GENERIC_EXECUTE);
        access.grfAccessMode = SET_ACCESS;
        access.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        access.Trustee.ptstrName = static_cast<LPWSTR>(reinterpret_cast<TOKEN_USER *>(user.data())->User.Sid);
        PACL only = nullptr;
        ::SetEntriesInAclW(1, &access, nullptr, &only);
        SECURITY_DESCRIPTOR next{};
        ::InitializeSecurityDescriptor(&next, SECURITY_DESCRIPTOR_REVISION);
        ::SetSecurityDescriptorDacl(&next, TRUE, only, FALSE);
        ::SetSecurityDescriptorControl(&next, SE_DACL_PROTECTED, SE_DACL_PROTECTED); // nothing inherited either
        m_worked = m_before && only && ::SetKernelObjectSecurity(m_handle, DACL_SECURITY_INFORMATION, &next);
        ::LocalFree(only);
#else
        m_before = QFileInfo(path).permissions();
        const auto look = QFileInfo(path).isDir() ? QFile::ReadOwner | QFile::ExeOwner : QFile::Permissions(QFile::ReadOwner);
        m_worked = QFile::setPermissions(path, what == Entirely ? QFile::Permissions() : look);
#endif
    }
    ~Closed() { open(); }
    Closed(const Closed &) = delete;
    Closed &operator=(const Closed &) = delete;
    bool worked() const { return m_worked; }
    void open()
    {
        if (m_path.isEmpty())
            return;
#ifdef Q_OS_WIN
        ::SetKernelObjectSecurity(m_handle, DACL_SECURITY_INFORMATION, m_before);
        ::CloseHandle(m_handle);
        ::LocalFree(m_before);
#else
        QFile::setPermissions(m_path, m_before);
#endif
        m_path.clear();
    }

private:
    QString m_path;
    bool m_worked = false;
#ifdef Q_OS_WIN
    HANDLE m_handle = INVALID_HANDLE_VALUE;
    PSECURITY_DESCRIPTOR m_before = nullptr;
#else
    QFile::Permissions m_before;
#endif
};

// A symbolic link; `target` is what is written in it. On Windows QFile::link makes a shortcut,
// which is something else, and only some accounts may make real links.
inline bool makeLink(const QString &target, const QString &link)
{
#ifdef Q_OS_WIN
    const QString whole = QDir::isAbsolutePath(target) ? target : QFileInfo(link).path() + u'/' + target;
    const DWORD kind = (QFileInfo(whole).isDir() ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0) | 0x2; // without being an administrator
    return ::CreateSymbolicLinkW(QDir::toNativeSeparators(link).toStdWString().c_str(),
                                 QDir::toNativeSeparators(target).toStdWString().c_str(), kind) != 0;
#else
    return ::symlink(QFile::encodeName(target).constData(), QFile::encodeName(link).constData()) == 0;
#endif
}

// Whether deleted things can go to a trash at all; Wine has none without a desktop.
inline bool hasTrash(const QString &dir)
{
#ifdef Q_OS_WIN
    QFile file(dir + QStringLiteral("/trash-test"));
    const bool made = file.open(QIODevice::WriteOnly);
    file.close();
    const bool gone = made && file.moveToTrash();
    file.remove(); // from the trash, or from where it still is
    return gone;
#elif defined(Q_OS_MACOS)
    // There is only the user's own, which tests leave alone, except on a machine made for them.
    if (!qEnvironmentVariableIsSet("CI"))
        return false;
    QFile file(dir + QStringLiteral("/trash-test"));
    const bool made = file.open(QIODevice::WriteOnly);
    file.close();
    const bool gone = made && file.moveToTrash();
    const bool found = gone && file.open(QIODevice::ReadOnly); // not every program may look in there
    file.close();
    file.remove();
    return found;
#else
    Q_UNUSED(dir);
    return true;
#endif
}

// The file as it lies in the trash, by the name it had. Empty if it is not there.
inline QString inTrash(const QString &name)
{
#ifdef Q_OS_WIN
    // $R holds the file and $I, of the same name otherwise, where it came from.
    const QDir bins(QDir::rootPath() + QStringLiteral("$Recycle.Bin"));
    QFileInfo latest;
    for (const QString &bin : bins.entryList(QDir::Dirs | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
        const QDir dir(bins.filePath(bin));
        for (const QFileInfo &about : dir.entryInfoList({QStringLiteral("$I*")}, QDir::Files | QDir::Hidden | QDir::System)) {
            QFile file(about.filePath());
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QByteArray all = file.readAll().mid(28); // after the version, the size, the time and the length
            const QString from = QString::fromUtf16(reinterpret_cast<const char16_t *>(all.constData()), all.size() / 2);
            if (from.left(from.indexOf(QChar(0))).endsWith(u'\\' + name) && (!latest.exists() || about.lastModified() > latest.lastModified()))
                latest = about;
        }
    }
    return latest.exists() ? latest.path() + QStringLiteral("/$R") + latest.fileName().mid(2) : QString();
#elif defined(Q_OS_MACOS)
    return QDir::homePath() + QStringLiteral("/.Trash/") + name;
#else
    return qEnvironmentVariable("XDG_DATA_HOME") + QStringLiteral("/Trash/files/") + name;
#endif
}

// Puts a file in the place of another, as most editors do when saving.
inline bool replace(const QString &from, const QString &to)
{
#ifdef Q_OS_WIN
    return ::MoveFileExW(QDir::toNativeSeparators(from).toStdWString().c_str(),
                         QDir::toNativeSeparators(to).toStdWString().c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return std::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
#endif
}

// Stays the same while a file is the same one, whatever its name.
inline quint64 identity(const QString &path)
{
#ifdef Q_OS_WIN
    const HANDLE file = ::CreateFileW(QDir::toNativeSeparators(path).toStdWString().c_str(), FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    ::GetFileInformationByHandle(file, &info);
    ::CloseHandle(file);
    return (quint64(info.nFileIndexHigh) << 32) | info.nFileIndexLow;
#else
    struct stat info{};
    ::stat(QFile::encodeName(path).constData(), &info);
    return info.st_ino;
#endif
}

}

#define NEEDS_TRASH(dir) do { if (!onsystem::hasTrash(dir)) QSKIP("this system has no recycle bin"); } while (false)
#define NEEDS_RIGHTS() do { if (!onsystem::rightsCount()) QSKIP("root ignores permissions"); } while (false)
#ifdef Q_OS_WIN
#define NEEDS_LINKS(dir) do { \
    if (!onsystem::makeLink(QStringLiteral("nowhere"), (dir) + QStringLiteral("/link-test"))) QSKIP("this account may not make links"); \
    QFile::remove((dir) + QStringLiteral("/link-test")); } while (false)
#else
#define NEEDS_LINKS(dir) do {} while (false)
#endif
