#include "common/foldercopy.h"

#include <QDir>
#include <QFileInfo>
#include <QThread>

#include <algorithm>
#include <cstring>
#include <qt_windows.h>
#include <string_view>
#include <utility>

#ifndef SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE
#define SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE 0x2
#endif

namespace scrapbook {
namespace {

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr DWORD kBlock = 1 << 16;

struct Handle {
    explicit Handle(HANDLE h) : value(h) {}
    ~Handle() { close(); }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    explicit operator bool() const { return value != INVALID_HANDLE_VALUE; }
    bool close()
    {
        const HANDLE h = std::exchange(value, INVALID_HANDLE_VALUE);
        return h == INVALID_HANDLE_VALUE || ::CloseHandle(h);
    }
    HANDLE value;
};

// Virus scanners and OneDrive hold new files for a moment. Tries again for half a second at most.
template <typename Try>
bool patiently(Try attempt)
{
    for (int waited = 0;; waited += 25) {
        if (attempt())
            return true;
        const DWORD code = ::GetLastError();
        if ((code != ERROR_SHARING_VIOLATION && code != ERROR_LOCK_VIOLATION) || waited >= 500)
            return false;
        QThread::msleep(25);
        ::SetLastError(code);
    }
}

HANDLE openPatiently(const fs::path &path, DWORD access, DWORD flags)
{
    HANDLE file = INVALID_HANDLE_VALUE;
    patiently([&] {
        file = ::CreateFileW(path.c_str(), access, kShareAll, nullptr, OPEN_EXISTING, flags, nullptr);
        return file != INVALID_HANDLE_VALUE;
    });
    return file;
}

Entry failed(DWORD code)
{
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ? Entry::None : Entry::Unknown;
}

// What an open handle leads to. Files that OneDrive keeps online are ordinary files.
Entry entryOf(HANDLE file)
{
    if (::GetFileType(file) != FILE_TYPE_DISK)
        return Entry::Other;
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!::GetFileInformationByHandleEx(file, FileAttributeTagInfo, &info, sizeof info)) {
        BY_HANDLE_FILE_INFORMATION plain{}; // some drives know no links
        if (!::GetFileInformationByHandle(file, &plain))
            return Entry::Unknown;
        info.FileAttributes = plain.dwFileAttributes & ~DWORD(FILE_ATTRIBUTE_REPARSE_POINT);
    }
    if ((info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(info.ReparseTag))
        return Entry::Link; // a symbolic link or a junction
    return info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY ? Entry::Folder : Entry::File;
}

// The whole path of what is there, with links followed and names as they are on the disk.
bool finalPath(const fs::path &path, fs::path *result)
{
    const Handle file(::CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, kShareAll, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (!file)
        return false;
    std::wstring name(512, L'\0');
    DWORD size = ::GetFinalPathNameByHandleW(file.value, name.data(), DWORD(name.size()), FILE_NAME_NORMALIZED);
    if (size >= name.size()) {
        name.resize(size + 1);
        size = ::GetFinalPathNameByHandleW(file.value, name.data(), DWORD(name.size()), FILE_NAME_NORMALIZED);
    }
    if (size == 0 || size >= name.size())
        return false;
    name.resize(size);
    *result = fs::path(name);
    return true;
}

bool readBlock(HANDLE file, char *buffer, DWORD *read)
{
    return patiently([&] { return ::ReadFile(file, buffer, kBlock, read, nullptr) != 0; });
}

bool sameBytes(const fs::path &a, const fs::path &b)
{
    const Handle first(openPatiently(a, GENERIC_READ, FILE_FLAG_SEQUENTIAL_SCAN));
    const Handle second(openPatiently(b, GENERIC_READ, FILE_FLAG_SEQUENTIAL_SCAN));
    if (!first || !second)
        return false;
    std::vector<char> one(kBlock), two(kBlock);
    while (true) {
        DWORD n = 0, m = 0;
        if (!readBlock(first.value, one.data(), &n) || !readBlock(second.value, two.data(), &m))
            return false;
        if (n != m || std::memcmp(one.data(), two.data(), n) != 0)
            return false;
        if (n == 0)
            return true;
    }
}

bool sameName(const fs::path &a, const fs::path &b)
{
    const std::wstring &one = a.native(), &two = b.native();
    return ::CompareStringOrdinal(one.data(), int(one.size()), two.data(), int(two.size()), TRUE) == CSTR_EQUAL;
}

class WindowsCopier final : public Copier
{
public:
    explicit WindowsCopier(fs::path oldFolder) : m_old(std::move(oldFolder)) {}

    QString error() const override { return m_error; }

    bool makeDirs(const fs::path &dir) override
    {
        if (entryBehind(dir) == Entry::Folder)
            return true;
        if (dir.has_parent_path() && dir.parent_path() != dir && !makeDirs(dir.parent_path()))
            return false;
        if (!::CreateDirectoryW(dir.c_str(), nullptr))
            return fail(QStringLiteral("Could not create %1").arg(show(dir)), ::GetLastError());
        m_created.push_back(dir);
        return true;
    }

    bool startStaging(const fs::path &dir) override
    {
        if (!::CreateDirectoryW(dir.c_str(), nullptr))
            return fail(QStringLiteral("Could not write in %1").arg(show(dir.parent_path())), ::GetLastError());
        m_created.push_back(dir);
        m_staging = dir;
        return true;
    }

    bool stage(const fs::path &source, const fs::path &target) override
    {
        const fs::path waiting = m_staging / std::to_wstring(m_moves.size());
        if (!copy(source, waiting, source))
            return false;
        m_moves.push_back({waiting, target, false});
        return true;
    }

    // Each file was flushed when it was copied. There is no safe way to ask for a whole drive.
    bool finish() override
    {
        for (Move &move : m_moves) {
            if (!renameNew(move.waiting, move.target))
                return fail(QStringLiteral("Could not create %1").arg(show(move.target)), ::GetLastError());
            move.done = true;
        }
        return true;
    }

    void removeStaging() override
    {
        patiently([&] { return ::RemoveDirectoryW(m_staging.c_str()) != 0; });
    }

    void undo() override
    {
        for (Move &move : m_moves) {
            if (move.done)
                renameNew(move.target, move.waiting);
        }
        for (auto it = m_created.rbegin(); it != m_created.rend(); ++it) {
            const DWORD attributes = ::GetFileAttributesW(it->c_str()); // of a link itself, not what it leads to
            if (attributes == INVALID_FILE_ATTRIBUTES)
                continue;
            if (attributes & FILE_ATTRIBUTE_READONLY)
                ::SetFileAttributesW(it->c_str(), attributes & ~DWORD(FILE_ATTRIBUTE_READONLY));
            patiently([&] {
                return (attributes & FILE_ATTRIBUTE_DIRECTORY
                            ? ::RemoveDirectoryW(it->c_str()) // only works on empty folders, which is the point
                            : ::DeleteFileW(it->c_str())) != 0;
            });
        }
        m_moves.clear();
        m_created.clear();
    }

private:
    struct Move {
        fs::path waiting;
        fs::path target;
        bool done;
    };

    bool fail(const QString &what, DWORD code)
    {
        m_error = QStringLiteral("%1: %2").arg(what, qt_error_string(int(code)).trimmed());
        return false;
    }

    // Never replaces anything: that would take MOVEFILE_REPLACE_EXISTING.
    static bool renameNew(const fs::path &from, const fs::path &to)
    {
        return patiently([&] { return ::MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != 0; });
    }

    // The times, and whether it is hidden or read-only. Best effort, as some drives keep neither.
    static void copyDetails(HANDLE from, HANDLE to)
    {
        FILE_BASIC_INFO info{};
        if (!::GetFileInformationByHandleEx(from, FileBasicInfo, &info, sizeof info))
            return;
        const bool folder = info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        info.FileAttributes &= folder ? FILE_ATTRIBUTE_HIDDEN : FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_READONLY;
        if (info.FileAttributes == 0)
            info.FileAttributes = FILE_ATTRIBUTE_NORMAL;
        info.ChangeTime.QuadPart = 0; // the system's own
        ::SetFileInformationByHandle(to, FileBasicInfo, &info, sizeof info);
    }

    // `unit` is the day folder, board or backup being copied as a whole.
    bool copy(const fs::path &source, const fs::path &target, const fs::path &unit)
    {
        switch (entryAt(source)) {
        case Entry::File: return copyFile(source, target);
        case Entry::Folder: return copyFolder(source, target, unit);
        case Entry::Link: return copyLink(source, target, unit);
        case Entry::Other:
            m_error = QStringLiteral("%1 is a special file and cannot be copied").arg(show(source));
            return false;
        case Entry::None:
        case Entry::Unknown: break;
        }
        return fail(QStringLiteral("Could not read %1").arg(show(source)), ::GetLastError());
    }

    bool copyFolder(const fs::path &source, const fs::path &target, const fs::path &unit)
    {
        std::vector<fs::path> names;
        if (!listFolder(source, &names))
            return fail(QStringLiteral("Could not read %1").arg(show(source)), ::GetLastError());
        if (!::CreateDirectoryW(target.c_str(), nullptr))
            return fail(QStringLiteral("Could not create %1").arg(show(target)), ::GetLastError());
        m_created.push_back(target);
        for (const fs::path &name : names) {
            if (!copy(source / name, target / name, unit))
                return false;
        }
        const Handle from(openPatiently(source, FILE_READ_ATTRIBUTES, FILE_FLAG_BACKUP_SEMANTICS));
        const Handle to(openPatiently(target, FILE_WRITE_ATTRIBUTES, FILE_FLAG_BACKUP_SEMANTICS));
        if (from && to)
            copyDetails(from.value, to.value);
        return true;
    }

    bool copyFile(const fs::path &source, const fs::path &target)
    {
        const auto badRead = [&] { return fail(QStringLiteral("Could not read %1").arg(show(source)), ::GetLastError()); };
        const auto badWrite = [&] { return fail(QStringLiteral("Could not copy %1").arg(show(source)), ::GetLastError()); };
        const Handle in(openPatiently(source, GENERIC_READ, FILE_FLAG_SEQUENTIAL_SCAN));
        if (!in)
            return badRead();
        Handle out(::CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!out)
            return badWrite();
        m_created.push_back(target);
        std::vector<char> buffer(kBlock);
        while (true) {
            DWORD n = 0;
            if (!readBlock(in.value, buffer.data(), &n))
                return badRead();
            if (n == 0)
                break;
            for (DWORD written = 0; written < n;) {
                DWORD w = 0;
                if (!::WriteFile(out.value, buffer.data() + written, n - written, &w, nullptr))
                    return badWrite();
                if (w == 0) {
                    ::SetLastError(ERROR_WRITE_FAULT);
                    return badWrite();
                }
                written += w;
            }
        }
        copyDetails(in.value, out.value);
        if (!::FlushFileBuffers(out.value) || !out.close())
            return badWrite();
        if (!sameBytes(source, target)) {
            m_error = QStringLiteral("The copy of %1 did not match the original").arg(show(source));
            return false;
        }
        return true;
    }

    bool copyLink(const fs::path &source, const fs::path &target, const fs::path &unit)
    {
        const QString text = QFileInfo(show(source)).readSymLink();
        if (text.isEmpty()) {
            m_error = QStringLiteral("%1 is a link that cannot be read").arg(show(source));
            return false;
        }
        std::wstring to = QDir::toNativeSeparators(text).toStdWString();
        fs::path destination, home;
        if (finalPath(source, &destination)) {
            const bool keepsWorking = QDir::isRelativePath(text) && source != unit && finalPath(unit, &home)
                && contains(home, destination);
            if (!keepsWorking && contains(m_old, destination)) {
                // It points at something else in the old folder; copy that instead, so
                // the new folder does not depend on the old one.
                if (entryBehind(destination) == Entry::File)
                    return copyFile(destination, target);
                m_error = QStringLiteral("%1 links to another part of the old folder").arg(show(source));
                return false;
            }
            if (!keepsWorking)
                to = QDir::toNativeSeparators(show(destination)).toStdWString();
        }
        // Windows lets only some users make links. What one leads to is not copied unasked.
        const DWORD attributes = ::GetFileAttributesW(source.c_str());
        const bool folder = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
        const DWORD kind = folder ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0;
        if (!::CreateSymbolicLinkW(target.c_str(), to.c_str(), kind | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE)
            && !(::GetLastError() == ERROR_INVALID_PARAMETER && ::CreateSymbolicLinkW(target.c_str(), to.c_str(), kind)))
            return fail(QStringLiteral("%1 is a link, and Windows did not let it be copied").arg(show(source)), ::GetLastError());
        m_created.push_back(target);
        return true;
    }

    fs::path m_old;
    fs::path m_staging;
    std::vector<fs::path> m_created;
    std::vector<Move> m_moves;
    QString m_error;
};

}

// Written with \\?\ in front, so that long paths and odd names work everywhere.
fs::path toFs(const QString &path)
{
    QString native = QDir::toNativeSeparators(QDir::cleanPath(path));
    if (native.startsWith(QStringLiteral("\\\\?\\")) || native.startsWith(QStringLiteral("\\\\.\\")))
        return fs::path(native.toStdWString());
    if (!QDir::isAbsolutePath(path))
        return fs::path(native.toStdWString());
    if (native.startsWith(QStringLiteral("\\\\")))
        return fs::path((QStringLiteral("\\\\?\\UNC\\") + native.mid(2)).toStdWString());
    if (native.startsWith(u'\\')) // on the current drive
        native = QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
    return fs::path((QStringLiteral("\\\\?\\") + native).toStdWString());
}

QString show(const fs::path &path)
{
    QString text = QString::fromStdWString(path.wstring());
    if (text.startsWith(QStringLiteral("\\\\?\\UNC\\")))
        text.replace(0, 8, QStringLiteral("\\\\"));
    else if (text.startsWith(QStringLiteral("\\\\?\\")))
        text.remove(0, 4);
    return QDir::fromNativeSeparators(text);
}

fs::path resolved(const QString &path)
{
    QString there = QDir::cleanPath(path);
    QStringList rest;
    fs::path result;
    while (!finalPath(toFs(there), &result)) {
        const qsizetype slash = there.lastIndexOf(u'/');
        if (slash <= 0 || slash == there.size() - 1)
            return toFs(path); // not even the drive
        rest.prepend(there.mid(slash + 1));
        there.truncate(slash);
        if (there.endsWith(u':'))
            there += u'/';
    }
    for (const QString &name : std::as_const(rest))
        result /= fs::path(name.toStdWString());
    return result;
}

bool samePath(const fs::path &a, const fs::path &b) { return contains(a, b) && contains(b, a); }

bool contains(const fs::path &outer, const fs::path &inner)
{
    // A drive ends in a separator, which counts as an empty name.
    const auto names = [](const fs::path &path) {
        std::vector<fs::path> all;
        for (const fs::path &name : path) {
            if (!name.empty())
                all.push_back(name);
        }
        return all;
    };
    const std::vector<fs::path> one = names(outer), two = names(inner);
    return one.size() <= two.size() && std::equal(one.begin(), one.end(), two.begin(), sameName);
}

Entry entryAt(const fs::path &path)
{
    const Handle file(::CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, kShareAll, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    return file ? entryOf(file.value) : failed(::GetLastError());
}

Entry entryBehind(const fs::path &path)
{
    const Handle file(::CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, kShareAll, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    return file ? entryOf(file.value) : failed(::GetLastError());
}

qint64 sizeOf(const fs::path &file)
{
    const Handle open(::CreateFileW(file.c_str(), FILE_READ_ATTRIBUTES, kShareAll, nullptr, OPEN_EXISTING, 0, nullptr));
    LARGE_INTEGER size{};
    return open && ::GetFileSizeEx(open.value, &size) ? size.QuadPart : -1;
}

bool canWriteIn(const fs::path &folder)
{
    return bool(Handle(::CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY, kShareAll,
                                     nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr)));
}

bool listFolder(const fs::path &dir, std::vector<fs::path> *names)
{
    WIN32_FIND_DATAW found{};
    const HANDLE search = ::FindFirstFileExW((dir / L"*").c_str(), FindExInfoBasic, &found, FindExSearchNameMatch, nullptr, 0);
    if (search == INVALID_HANDLE_VALUE)
        return false;
    do {
        const std::wstring_view name = found.cFileName;
        if (name != L"." && name != L"..")
            names->push_back(fs::path(name));
    } while (::FindNextFileW(search, &found));
    const DWORD code = ::GetLastError();
    ::FindClose(search);
    std::ranges::sort(*names);
    ::SetLastError(code);
    return code == ERROR_NO_MORE_FILES;
}

bool sameContents(const fs::path &a, const fs::path &b)
{
    const Entry first = entryAt(a), second = entryAt(b);
    if (first == Entry::Link || second == Entry::Link) {
        fs::path one, two;
        return finalPath(a, &one) && finalPath(b, &two) && samePath(one, two);
    }
    if (first != second)
        return false;
    if (first == Entry::File)
        return sameBytes(a, b);
    if (first != Entry::Folder)
        return false;
    std::vector<fs::path> names, others;
    if (!listFolder(a, &names) || !listFolder(b, &others) || names != others)
        return false;
    return std::ranges::all_of(names, [&](const fs::path &name) { return sameContents(a / name, b / name); });
}

std::unique_ptr<Copier> Copier::from(const fs::path &oldFolder)
{
    return std::make_unique<WindowsCopier>(oldFolder);
}

}
