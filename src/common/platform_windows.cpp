#include "common/platform.h"

#include "common/foldercopy.h"

#include <QDir>
#include <QFileDevice>
#include <QTemporaryFile>
#include <QThread>

#include <io.h>
#include <qt_windows.h>

namespace scrapbook::platform {
namespace {

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

QString systemError(DWORD code)
{
    return qt_error_string(int(code)).trimmed();
}

}

FileState stateOf(const QString &path)
{
    // Asking only for attributes works even while another program holds the file.
    const HANDLE file = ::CreateFileW(toFs(path).c_str(), FILE_READ_ATTRIBUTES, kShareAll, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD code = ::GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND)
            return {FileState::Missing, {}};
        return {FileState::Error, systemError(code)};
    }
    BY_HANDLE_FILE_INFORMATION info{};
    const bool onDisk = ::GetFileType(file) == FILE_TYPE_DISK;
    const bool known = onDisk && ::GetFileInformationByHandle(file, &info);
    const DWORD code = ::GetLastError();
    ::CloseHandle(file);
    if (onDisk && !known)
        return {FileState::Error, systemError(code)};
    const bool regular = onDisk && !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    return {regular ? FileState::Regular : FileState::Other, {}};
}

// Folders of a user are already closed to others, and what is made in them inherits that. Rights of
// our own would shut out the system too, and with it backups.
bool makeDir(const QString &path)
{
    return QDir().mkdir(path);
}

bool syncToDisk(QFileDevice &file, QString *error)
{
    if (!file.flush()) {
        *error = file.errorString();
        return false;
    }
    const int fd = file.handle();
    const HANDLE handle = fd == -1 ? INVALID_HANDLE_VALUE : HANDLE(::_get_osfhandle(fd));
    if (handle == INVALID_HANDLE_VALUE) {
        *error = systemError(ERROR_INVALID_HANDLE);
        return false;
    }
    if (!::FlushFileBuffers(handle)) {
        *error = systemError(::GetLastError());
        return false;
    }
    return true;
}

void syncDir(const QString &path)
{
    const HANDLE folder = ::CreateFileW(toFs(path).c_str(), GENERIC_WRITE, kShareAll, nullptr,
                                        OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (folder == INVALID_HANDLE_VALUE)
        return;
    ::FlushFileBuffers(folder);
    ::CloseHandle(folder);
}

NewFile::NewFile(const QString &pattern) : m_file(std::make_unique<QTemporaryFile>(pattern)) {}

NewFile::~NewFile()
{
    if (!m_name.isEmpty())
        ::DeleteFileW(toFs(m_name).c_str());
}

bool NewFile::write(const QByteArray &data, QString *error)
{
    if (!m_file->open() || m_file->write(data) != data.size()) {
        *error = m_file->errorString();
        return false;
    }
    if (!syncToDisk(*m_file, error))
        return false;
    // An open file cannot be renamed, and QTemporaryFile only really closes when it is destroyed.
    m_name = m_file->fileName();
    m_file->setAutoRemove(false);
    m_file.reset();
    return true;
}

bool NewFile::putAt(const QString &target, QString *error)
{
    const fs::path from = toFs(m_name), to = toFs(target);
    for (int waited = 0;; waited += 25) {
        // Without MOVEFILE_REPLACE_EXISTING it refuses to replace anything.
        if (::MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) {
            m_name.clear();
            return true;
        }
        const DWORD code = ::GetLastError();
        const bool busy = code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION;
        if (!busy || waited >= 500) {
            *error = systemError(code);
            return false;
        }
        QThread::msleep(25);
    }
}

bool isBusy(const QString &path)
{
    // Replacing a file needs the right to delete it. Nothing is deleted here.
    const HANDLE file = ::CreateFileW(toFs(path).c_str(), GENERIC_READ | DELETE, kShareAll, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        ::CloseHandle(file);
        return false;
    }
    const DWORD code = ::GetLastError();
    return code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION;
}

}
