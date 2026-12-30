#pragma once
#include <QByteArray>
#include <QString>

#include <memory>

class QFileDevice;
class QTemporaryFile;

// What saving a file needs from the system.
namespace scrapbook::platform {

struct FileState {
    enum Kind { Missing, Regular, Other, Error };
    Kind kind = Error;
    QString error; // readable, for Error
};
FileState stateOf(const QString &path); // follows links

// Makes a folder that only the user can open.
bool makeDir(const QString &path);

// Pushes an open file's contents to the disk itself.
bool syncToDisk(QFileDevice &file, QString *error);
// Makes a rename inside the folder survive a power cut. Best effort.
void syncDir(const QString &path);

// A file that is written under a temporary name first, so that a crash cannot leave half of it.
// Goes away again unless it was put somewhere.
class NewFile
{
public:
    explicit NewFile(const QString &pattern); // with XXXXXX in it, in the folder it will be put in
    ~NewFile();
    bool write(const QByteArray &data, QString *error); // all of it, down to the disk itself
    bool putAt(const QString &target, QString *error);  // refuses to replace anything

private:
    Q_DISABLE_COPY_MOVE(NewFile)
    std::unique_ptr<QTemporaryFile> m_file;
    QString m_name; // on Windows, once the file is closed
};

// Whether another program holds the file so that it cannot be read or replaced just now. On
// Windows virus scanners and OneDrive do, for a moment; on Linux nothing can.
bool isBusy(const QString &path);

}
