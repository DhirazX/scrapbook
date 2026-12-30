#pragma once
#include <QString>

#include <filesystem>
#include <memory>
#include <vector>

// What changing a folder needs from the system. Everything here takes and gives whole paths.
namespace scrapbook {

namespace fs = std::filesystem;

fs::path toFs(const QString &path);
QString show(const fs::path &path);

// Follows links as far as the path exists; the rest is taken literally.
fs::path resolved(const QString &path);
// Of two resolved paths. Where the system ignores upper and lower case, so do these.
bool samePath(const fs::path &a, const fs::path &b);
bool contains(const fs::path &outer, const fs::path &inner);

enum class Entry { None, File, Folder, Link, Other, Unknown /* cannot be told */ };
Entry entryAt(const fs::path &path);     // of the name itself, which may be a link
Entry entryBehind(const fs::path &path); // of what it leads to, never a Link
inline bool isTaken(const fs::path &path)
{
    const Entry there = entryAt(path);
    return there != Entry::None && there != Entry::Unknown;
}

qint64 sizeOf(const fs::path &file); // -1 if it cannot be told
bool canWriteIn(const fs::path &folder);
// Names directly inside a folder, sorted. False if it cannot be read.
bool listFolder(const fs::path &dir, std::vector<fs::path> *names);
// True if both hold the same names and bytes. Unreadable counts as different.
bool sameContents(const fs::path &a, const fs::path &b);

// Copies without ever replacing anything, and can undo exactly what it did.
class Copier
{
public:
    static std::unique_ptr<Copier> from(const fs::path &oldFolder);
    virtual ~Copier() = default;

    virtual QString error() const = 0;
    virtual bool makeDirs(const fs::path &dir) = 0;
    virtual bool startStaging(const fs::path &dir) = 0;
    // Copies a file, link or whole folder into the staging folder, to be put at `target`.
    virtual bool stage(const fs::path &source, const fs::path &target) = 0;
    // Puts everything staged in place.
    virtual bool finish() = 0;
    virtual void removeStaging() = 0;
    virtual void undo() = 0;
};

}
