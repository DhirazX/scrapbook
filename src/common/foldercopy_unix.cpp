#include "common/foldercopy.h"

#include <QDir>
#include <QFile>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace scrapbook {
namespace {

Entry entryOf(const fs::file_status &status)
{
    switch (status.type()) {
    case fs::file_type::not_found: return Entry::None;
    case fs::file_type::none: return Entry::Unknown;
    case fs::file_type::regular: return Entry::File;
    case fs::file_type::directory: return Entry::Folder;
    case fs::file_type::symlink: return Entry::Link;
    default: return Entry::Other;
    }
}

std::array<timespec, 2> timesOf(const struct stat &info)
{
#ifdef Q_OS_MACOS
    return {info.st_atimespec, info.st_mtimespec};
#else
    return {info.st_atim, info.st_mtim};
#endif
}

#ifdef Q_OS_MACOS
// Folders there usually take a name in any case and either way of writing accents.
QString plainName(const fs::path &name) { return show(name).normalized(QString::NormalizationForm_C).toCaseFolded(); }
#endif

struct Fd {
    explicit Fd(int fd) : value(fd) {}
    ~Fd() { close(); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    bool close()
    {
        const int fd = std::exchange(value, -1);
        return fd < 0 || ::close(fd) == 0;
    }
    int value;
};

ssize_t readSome(int fd, char *buffer, size_t size)
{
    size_t total = 0;
    while (total < size) {
        const ssize_t n = ::read(fd, buffer + total, size - total);
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0)
            return -1;
        if (n == 0)
            break;
        total += size_t(n);
    }
    return ssize_t(total);
}

bool sameBytes(const fs::path &a, const fs::path &b)
{
    const Fd first(::open(a.c_str(), O_RDONLY | O_CLOEXEC));
    const Fd second(::open(b.c_str(), O_RDONLY | O_CLOEXEC));
    if (first.value < 0 || second.value < 0)
        return false;
    std::vector<char> one(1 << 16);
    std::vector<char> two(1 << 16);
    while (true) {
        const ssize_t n = readSome(first.value, one.data(), one.size());
        const ssize_t m = readSome(second.value, two.data(), two.size());
        if (n < 0 || n != m || std::memcmp(one.data(), two.data(), size_t(n)) != 0)
            return false;
        if (n == 0)
            return true;
    }
}

// Copies without ever replacing anything, and can undo exactly what it did.
class UnixCopier final : public Copier
{
public:
    explicit UnixCopier(fs::path oldFolder) : m_old(std::move(oldFolder)) {}

    QString error() const override { return m_error; }

    bool makeDirs(const fs::path &dir) override
    {
        std::error_code ec;
        if (fs::is_directory(dir, ec))
            return true;
        if (dir.has_parent_path() && dir.parent_path() != dir && !makeDirs(dir.parent_path()))
            return false;
        if (::mkdir(dir.c_str(), 0700) != 0)
            return fail(QStringLiteral("Could not create %1").arg(show(dir)), errno);
        m_created.push_back(dir);
        return true;
    }

    bool startStaging(const fs::path &dir) override
    {
        if (::mkdir(dir.c_str(), 0700) != 0)
            return fail(QStringLiteral("Could not write in %1").arg(show(dir.parent_path())), errno);
        m_created.push_back(dir);
        m_staging = dir;
        return true;
    }

    // Copies a file, link or whole folder into the staging folder, to be put at `target`.
    bool stage(const fs::path &source, const fs::path &target) override
    {
        const fs::path waiting = m_staging / std::to_string(m_moves.size());
        if (!copy(source, waiting, source))
            return false;
        m_moves.push_back({waiting, target, false});
        return true;
    }

    // Puts everything staged in place.
    bool finish() override
    {
        if (!sync(m_staging))
            return false;
        for (Move &move : m_moves) {
            if (!renameNew(move.waiting, move.target))
                return fail(QStringLiteral("Could not create %1").arg(show(move.target)), errno);
            move.done = true;
        }
        return sync(m_staging);
    }

    void removeStaging() override
    {
        ::rmdir(m_staging.c_str());
    }

    void undo() override
    {
        for (Move &move : m_moves) {
            if (move.done)
                renameNew(move.target, move.waiting);
        }
        for (auto it = m_created.rbegin(); it != m_created.rend(); ++it) {
            if (::unlink(it->c_str()) != 0)
                ::rmdir(it->c_str()); // only works on empty folders, which is the point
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
    bool fail(const QString &what, int code)
    {
        m_error = QStringLiteral("%1: %2").arg(what, QString::fromLocal8Bit(std::strerror(code)));
        return false;
    }

    // Like rename(), but never replaces anything, not even an empty folder.
    static bool renameNew(const fs::path &from, const fs::path &to)
    {
#ifdef Q_OS_MACOS
        if (::renameatx_np(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_EXCL) == 0)
            return true;
#else
        if (::renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(), RENAME_NOREPLACE) == 0)
            return true;
#endif
        if (errno != EINVAL && errno != ENOSYS && errno != ENOTSUP)
            return false;
        // Some filesystems lack the flag, so look first.
        struct stat info{};
        if (::lstat(to.c_str(), &info) == 0) {
            errno = EEXIST;
            return false;
        }
        return ::rename(from.c_str(), to.c_str()) == 0;
    }

    bool sync(const fs::path &dir)
    {
        const Fd fd(::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
#ifdef Q_OS_MACOS
        const auto syncfs = [](int folder) {
            if (::fsync_volume_np(folder, SYNC_VOLUME_FULLSYNC | SYNC_VOLUME_WAIT) == 0)
                return 0;
            // Not every filesystem can. This starts writing everything, then empties the disk's own cache.
            ::sync();
            return ::fcntl(folder, F_FULLFSYNC) == -1 ? ::fsync(folder) : 0;
        };
#endif
        if (fd.value < 0 || syncfs(fd.value) != 0)
            return fail(QStringLiteral("Could not finish writing to %1").arg(show(dir)), errno);
        return true;
    }

    // `unit` is the day folder, board or backup being copied as a whole.
    bool copy(const fs::path &source, const fs::path &target, const fs::path &unit)
    {
        struct stat info{};
        if (::lstat(source.c_str(), &info) != 0)
            return fail(QStringLiteral("Could not read %1").arg(show(source)), errno);
        if (S_ISLNK(info.st_mode))
            return copyLink(source, target, unit);
        if (S_ISREG(info.st_mode))
            return copyFile(source, target);
        if (S_ISDIR(info.st_mode))
            return copyFolder(source, target, unit, info);
        m_error = QStringLiteral("%1 is a special file and cannot be copied").arg(show(source));
        return false;
    }

    bool copyFolder(const fs::path &source, const fs::path &target, const fs::path &unit, const struct stat &info)
    {
        std::vector<fs::path> names;
        if (!listFolder(source, &names))
            return fail(QStringLiteral("Could not read %1").arg(show(source)), errno ? errno : EACCES);
        if (::mkdir(target.c_str(), 0700) != 0)
            return fail(QStringLiteral("Could not create %1").arg(show(target)), errno);
        m_created.push_back(target);
        for (const fs::path &name : names) {
            if (!copy(source / name, target / name, unit))
                return false;
        }
        // Keep it writable for us: a read-only folder could be neither moved nor used.
        ::chmod(target.c_str(), (info.st_mode & 0777) | 0700);
        const std::array times = timesOf(info);
        ::utimensat(AT_FDCWD, target.c_str(), times.data(), 0);
        return true;
    }

    bool copyFile(const fs::path &source, const fs::path &target)
    {
        const Fd in(::open(source.c_str(), O_RDONLY | O_CLOEXEC));
        struct stat info{};
        if (in.value < 0 || ::fstat(in.value, &info) != 0)
            return fail(QStringLiteral("Could not read %1").arg(show(source)), errno);
        Fd out(::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600));
        const auto badWrite = [&](int code) {
            return fail(QStringLiteral("Could not copy %1").arg(show(source)), code);
        };
        if (out.value < 0)
            return badWrite(errno);
        m_created.push_back(target);
        std::vector<char> buffer(1 << 16);
        while (true) {
            const ssize_t n = readSome(in.value, buffer.data(), buffer.size());
            if (n < 0)
                return fail(QStringLiteral("Could not read %1").arg(show(source)), errno);
            if (n == 0)
                break;
            for (ssize_t written = 0; written < n;) {
                const ssize_t w = ::write(out.value, buffer.data() + written, size_t(n - written));
                if (w < 0 && errno == EINTR)
                    continue;
                if (w <= 0)
                    return badWrite(w < 0 ? errno : EIO);
                written += w;
            }
        }
        // Best effort: some filesystems, such as USB sticks, have no permissions.
        ::fchmod(out.value, info.st_mode & 0777);
        const std::array times = timesOf(info);
        ::futimens(out.value, times.data());
        if (!out.close())
            return badWrite(errno);
        if (!sameBytes(source, target)) {
            m_error = QStringLiteral("The copy of %1 did not match the original").arg(show(source));
            return false;
        }
        return true;
    }

    bool copyLink(const fs::path &source, const fs::path &target, const fs::path &unit)
    {
        std::error_code ec;
        fs::path text = fs::read_symlink(source, ec);
        if (ec)
            return fail(QStringLiteral("Could not read %1").arg(show(source)), ec.value());
        const fs::path destination = fs::canonical(source, ec);
        if (!ec) {
            const fs::path home = fs::canonical(unit.parent_path(), ec) / unit.filename();
            const bool keepsWorking = text.is_relative() && source != unit && contains(home, destination);
            if (!keepsWorking && contains(m_old, destination)) {
                // It points at something else in the old folder; copy that instead, so
                // the new folder does not depend on the old one.
                if (fs::is_regular_file(destination, ec))
                    return copyFile(destination, target);
                m_error = QStringLiteral("%1 links to another part of the old folder").arg(show(source));
                return false;
            }
            if (!keepsWorking)
                text = destination;
        }
        if (::symlink(text.c_str(), target.c_str()) != 0)
            return fail(QStringLiteral("Could not create the link %1").arg(show(target)), errno);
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

fs::path toFs(const QString &path) { return fs::path(QFile::encodeName(path).toStdString()); }
QString show(const fs::path &path) { return QFile::decodeName(QByteArray::fromStdString(path.string())); }

fs::path resolved(const QString &path)
{
    std::error_code ec;
    const fs::path result = fs::weakly_canonical(toFs(path), ec);
    return ec ? toFs(QDir::cleanPath(path)) : result;
}

#ifdef Q_OS_MACOS
bool samePath(const fs::path &a, const fs::path &b)
{
    if (a == b)
        return true;
    if (!contains(a, b) || !contains(b, a))
        return false;
    // A disk can also be set up to tell upper from lower case.
    std::error_code ec;
    return !fs::exists(a, ec) || !fs::exists(b, ec) || fs::equivalent(a, b, ec);
}

bool contains(const fs::path &outer, const fs::path &inner)
{
    return std::mismatch(outer.begin(), outer.end(), inner.begin(), inner.end(), [](const fs::path &a, const fs::path &b) {
        return plainName(a) == plainName(b);
    }).first == outer.end();
}
#else
bool samePath(const fs::path &a, const fs::path &b) { return a == b; }

bool contains(const fs::path &outer, const fs::path &inner)
{
    return std::ranges::mismatch(outer, inner).in1 == outer.end();
}
#endif

Entry entryAt(const fs::path &path)
{
    std::error_code ec;
    return entryOf(fs::symlink_status(path, ec));
}

Entry entryBehind(const fs::path &path)
{
    std::error_code ec;
    return entryOf(fs::status(path, ec));
}

qint64 sizeOf(const fs::path &file)
{
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    return ec ? -1 : qint64(size);
}

bool canWriteIn(const fs::path &folder)
{
    return ::access(folder.c_str(), R_OK | W_OK | X_OK) == 0;
}

bool listFolder(const fs::path &dir, std::vector<fs::path> *names)
{
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path name = it->path().filename();
#ifdef Q_OS_MACOS
        // Finder leaves these wherever someone looks, and on USB sticks one beside each file.
        if (name == ".DS_Store" || name.string().starts_with("._"))
            continue;
#endif
        names->push_back(name);
    }
    std::ranges::sort(*names);
    return !ec;
}

bool sameContents(const fs::path &a, const fs::path &b)
{
    std::error_code ec;
    const fs::file_status first = fs::symlink_status(a, ec);
    const fs::file_status second = fs::symlink_status(b, ec);
    if (first.type() == fs::file_type::symlink || second.type() == fs::file_type::symlink) {
        const fs::path target = fs::canonical(a, ec);
        if (ec)
            return false;
        return target == fs::canonical(b, ec) && !ec;
    }
    if (first.type() != second.type())
        return false;
    if (first.type() == fs::file_type::regular)
        return sameBytes(a, b);
    if (first.type() != fs::file_type::directory)
        return false;
    std::vector<fs::path> names;
    std::vector<fs::path> others;
    if (!listFolder(a, &names) || !listFolder(b, &others) || names != others)
        return false;
    return std::ranges::all_of(names, [&](const fs::path &name) { return sameContents(a / name, b / name); });
}

std::unique_ptr<Copier> Copier::from(const fs::path &oldFolder)
{
    return std::make_unique<UnixCopier>(oldFolder);
}

}
