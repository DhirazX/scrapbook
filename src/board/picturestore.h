#pragma once
#include <QByteArray>
#include <QImage>
#include <QSize>
#include <QString>

namespace scrapbook {

// The picture files that pages show, in one folder shared by all of them. A file is named
// after its content, so it never changes and the same picture is kept once. Nothing here
// deletes: undo, copies of pages, backups and the trash may still need a file.
// If a file no longer holds what its name says and the same picture is added again, the
// damaged file is copied to ".damaged" in the folder and then replaced by the good one.
// Safe to use from any thread.
class PictureStore
{
public:
    explicit PictureStore(QString folder) : m_folder(std::move(folder)) {}
    const QString &folder() const { return m_folder; }

    struct Added {
        QString name;  // for Element::picture; empty if it failed
        QSize size;    // in pixels, the way it is shown (after any rotation it asks for)
        QString error; // for the user
    };
    // Keeps the bytes of a picture file exactly as they are, once they are safely on disk.
    // Anything that is not a picture we can show is an error.
    Added add(const QByteArray &file) const;
    Added add(const QImage &image) const; // as PNG, for pictures that were never a file

    QString pathOf(const QString &name) const; // "" for a name that is not valid
    // "<32 lower case hex digits>.<png|jpg|webp|gif|svg|bmp>"; can never lead out of the folder.
    static bool validName(const QString &name);

private:
    QString m_folder;
};

}
