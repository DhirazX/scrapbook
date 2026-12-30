#include "onsystem.h"

#include "board/picturestore.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>

#include <atomic>
#ifndef Q_OS_WIN
#include <csignal>
#include <sys/resource.h>
#endif
#include <thread>
#include <vector>

using namespace scrapbook;

namespace {

QImage picture(int width = 60, int height = 40)
{
    QImage image(width, height, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    QPainter(&image).fillRect(5, 5, 20, 10, Qt::red);
    return image;
}

QByteArray encoded(const QImage &image, const char *format)
{
    QByteArray data;
    QBuffer buffer(&data);
    QImageWriter(&buffer, format).write(image);
    return data;
}

const QByteArray kGif = QByteArray::fromBase64("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7");
QByteArray svg(const QByteArray &inside, const QByteArray &size = "width=\"30\" height=\"20\"")
{
    return "<?xml version=\"1.0\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" "
        + size + ">" + inside + "</svg>";
}

// A JPEG that asks to be shown turned.
QByteArray turnedJpeg(char orientation)
{
    const QByteArray exif = QByteArray("Exif\0\0MM\0*\0\0\0\x08", 14) + QByteArray("\0\x01\x01\x12\0\x03\0\0\0\x01\0", 11)
        + orientation + QByteArray(6, '\0');
    const quint16 size = qToBigEndian(quint16(exif.size() + 2));
    return encoded(picture(), "jpg").insert(2, QByteArray("\xff\xe1") + QByteArray(reinterpret_cast<const char *>(&size), 2) + exif);
}

// A PNG header that claims any size, with nothing behind it.
QByteArray pngClaiming(quint32 width, quint32 height)
{
    QByteArray png = encoded(picture(), "png");
    qToBigEndian(width, png.data() + 16);
    qToBigEndian(height, png.data() + 20);
    quint32 crc = 0xffffffff;
    for (int i = 12; i < 29; ++i) {
        crc ^= uchar(png[i]);
        for (int bit = 0; bit < 8; ++bit)
            crc = crc & 1 ? (crc >> 1) ^ 0xedb88320 : crc >> 1;
    }
    qToBigEndian(~crc, png.data() + 29);
    return png;
}

// Child process: keeps adding different pictures until killed.
int addForever(const QString &folder)
{
    for (int i = 0;; ++i) {
        QImage image(300, 300, QImage::Format_RGB32);
        image.fill(QColor::fromRgb(QRgb(i)));
        if (!PictureStore(folder).add(encoded(image, "bmp")).error.isEmpty())
            return 1;
    }
}

}

class TestPictureStore : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    QString folder() const { return m_dir->filePath("boards/pictures"); }
    PictureStore store() const { return PictureStore(folder()); }
    static QByteArray contents(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<none>");
    }
    static void put(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }
    QStringList files() const { return QDir(folder()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot); }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(QDir(m_dir->path()).mkdir("boards"));
        qputenv("SCRAPBOOK_DATA", m_dir->filePath("root").toUtf8());
    }

    void keepsFilesAsTheyAre_data()
    {
        QTest::addColumn<QByteArray>("file");
        QTest::addColumn<QString>("ending");
        QTest::addColumn<QSize>("size");
        const QSize usual = picture().size();
        QTest::newRow("png") << encoded(picture(), "png") << ".png" << usual;
        QTest::newRow("jpg") << encoded(picture(), "jpg") << ".jpg" << usual;
        QTest::newRow("tiny jpg") << encoded(picture(1, 3), "jpg") << ".jpg" << QSize(1, 3);
        QTest::newRow("bmp") << encoded(picture(), "bmp") << ".bmp" << usual;
        QTest::newRow("gif") << kGif << ".gif" << QSize(1, 1);
        QTest::newRow("svg") << svg("<rect width=\"9\" height=\"9\"/>") << ".svg" << QSize(30, 20);
        QTest::newRow("bytes after the end") << encoded(picture(), "png") + "more" << ".png" << usual;
        for (char turn = 1; turn <= 8; ++turn)
            QTest::addRow("turned %d", turn) << turnedJpeg(turn) << ".jpg" << (turn >= 5 ? usual.transposed() : usual);
    }
    void keepsFilesAsTheyAre()
    {
        QFETCH(QByteArray, file);
        QFETCH(QString, ending);
        QFETCH(QSize, size);
        if (!QImageReader::supportedImageFormats().contains(ending.sliced(1).toLatin1()))
            QSKIP("no plugin for it here");
        const auto added = store().add(file);
        QCOMPARE(added.error, QString());
        QVERIFY(PictureStore::validName(added.name));
        QVERIFY(added.name.endsWith(ending));
        QCOMPARE(added.size, size);
        QCOMPARE(contents(store().pathOf(added.name)), file);
        QCOMPARE(files(), {added.name});
        QImageReader reader(store().pathOf(added.name));
        reader.setAutoTransform(true);
        QCOMPARE(reader.read().size(), size);
#ifndef Q_OS_WIN
        struct stat info{};
        QCOMPARE(::stat(qPrintable(store().pathOf(added.name)), &info), 0);
        QCOMPARE(int(info.st_mode & 0777), 0600);
#endif
    }

    void refuses_data()
    {
        QTest::addColumn<QByteArray>("file");
        const QByteArray png = encoded(picture(), "png");
        QTest::newRow("nothing") << QByteArray();
        QTest::newRow("text") << QByteArray("hello <svg> there");
        QTest::newRow("page") << QByteArray("<html><svg/></html>");
        QTest::newRow("only a beginning") << png.first(8);
        QTest::newRow("cut png") << png.first(png.size() / 2);
        QTest::newRow("only jpg signs") << QByteArray("\xff\xd8\xff");
        QTest::newRow("short riff") << QByteArray("RIFF");
        QTest::newRow("broken webp") << QByteArray("RIFF\x10\0\0\0WEBPVP8 ", 16);
        QTest::newRow("other riff") << QByteArray("RIFF\x10\0\0\0WAVEfmt ", 16);
        QTest::newRow("only bm") << QByteArray("BM");
        QTest::newRow("gif without a picture") << QByteArray("GIF89a");
        QTest::newRow("huge png") << pngClaiming(30000, 30000);
        QTest::newRow("wide png") << pngClaiming(1000000, 1);
        QTest::newRow("huge svg") << svg("", "width=\"900000\" height=\"900000\"");
        QTest::newRow("broken svg") << svg("<rect>");
        const QByteArray secret = "file://" + QFile::encodeName(QDir::tempPath()) + "/x.png";
        QTest::newRow("svg with a file") << svg("<image xlink:href=\"" + secret + "\" width=\"9\" height=\"9\"/>");
        QTest::newRow("svg with a path") << svg("<image href=\"../x.png\" width=\"9\" height=\"9\"/>");
        QTest::newRow("svg with an address") << svg("<image href=\"https://example.com/x.png\"/>");
        QTest::newRow("svg with an entity") << "<!DOCTYPE svg [<!ENTITY e \"/etc/x.png\">]>" + svg("<image xlink:href=\"&e;\"/>").sliced(22);
        QTest::newRow("svg in an svg") << svg("<image href=\"data:image/png;base64," + svg("<image href=\"/x.png\"/>").toBase64() + "\"/>");
        QTest::newRow("svg with a huge picture") << svg("<image href=\"data:image/png;base64," + pngClaiming(30000, 30000).toBase64() + "\"/>");
        QByteArray many;
        for (int i = 0; i < 10; ++i)
            many += "<image href=\"data:image/png;base64," + pngClaiming(4000, 4000).toBase64() + "\"/>";
        QTest::newRow("svg with many large ones") << svg(many);
    }
    void refuses()
    {
        QFETCH(QByteArray, file);
        const auto added = store().add(file);
        QVERIFY(!added.error.isEmpty());
        QCOMPARE(added.name, QString());
        QVERIFY(!QFileInfo::exists(folder())); // not even a folder
    }

    void svgWithItsOwnPictures()
    {
        const auto added = store().add(svg("<a href=\"https://example.com\"><image width=\"9\" height=\"9\" xlink:href=\"data:image/png;base64,"
                                           + encoded(picture(), "png").toBase64() + "\"/></a><use href=\"#x\"/>"));
        QCOMPARE(added.error, QString());
    }

    void imagesBecomePng()
    {
        QImage image(33, 22, QImage::Format_ARGB32);
        image.fill(QColor(10, 20, 30, 40));
        const auto added = store().add(image);
        QCOMPARE(added.error, QString());
        QVERIFY(added.name.endsWith(".png"));
        QCOMPARE(added.size, image.size());
        QCOMPARE(QImage(store().pathOf(added.name)).convertToFormat(image.format()), image);
        QCOMPARE(store().add(image).name, added.name);
        QVERIFY(!store().add(QImage()).error.isEmpty());
        QVERIFY(!store().add(QImage(40000, 1, QImage::Format_Mono)).error.isEmpty());
        QCOMPARE(files().size(), 1);
    }

    void theSamePictureIsKeptOnce()
    {
        const QByteArray file = encoded(picture(), "png");
        const auto first = store().add(file);
        const QString path = store().pathOf(first.name);
        const quint64 before = onsystem::identity(path);
        QVERIFY(before != 0);
        const auto second = store().add(file);
        QCOMPARE(second.name, first.name);
        QCOMPARE(second.size, first.size);
        QCOMPARE(onsystem::identity(path), before); // not written again
        QVERIFY(store().add(encoded(picture(61), "png")).name != first.name);
        QCOMPARE(files().size(), 2);
    }

    void aDamagedFileIsRepairedAndKept()
    {
        const QByteArray file = encoded(picture(), "png");
        const QString name = store().add(file).name, path = store().pathOf(name);
        put(path, "damaged");
        const auto again = store().add(file);
        QCOMPARE(again.error, QString());
        QCOMPARE(again.name, name);
        QCOMPARE(contents(path), file);
        const QDir aside(folder() + "/.damaged");
        const QStringList kept = aside.entryList(QDir::Files);
        QCOMPARE(kept.size(), 1);
        QVERIFY(kept[0].startsWith(name));
        QCOMPARE(contents(aside.filePath(kept[0])), QByteArray("damaged"));

        // When it cannot be put aside, nothing is replaced.
        put(path, "damaged again");
        onsystem::Closed closed(aside.path());
        const auto refused = store().add(file);
        closed.open();
        if (onsystem::rightsCount()) {
            QVERIFY(!refused.error.isEmpty());
            QCOMPARE(contents(path), QByteArray("damaged again"));
        }
    }

    void links()
    {
        NEEDS_LINKS(m_dir->path());
        const QByteArray file = encoded(picture(), "png");
        // The whole folder kept elsewhere.
        QVERIFY(QDir(m_dir->path()).mkdir("elsewhere"));
        QVERIFY(onsystem::makeLink(m_dir->filePath("elsewhere"), folder()));
        const auto added = store().add(file);
        QCOMPARE(added.error, QString());
        QCOMPARE(contents(m_dir->filePath("elsewhere/" + added.name)), file);
        // One picture kept elsewhere: used, and repaired there.
        const QString path = store().pathOf(added.name), real = m_dir->filePath("real.png");
        QVERIFY(QFile::rename(path, real));
        QVERIFY(onsystem::makeLink(real, path));
        QCOMPARE(store().add(file).error, QString());
        put(real, "damaged");
        QCOMPARE(store().add(file).error, QString());
        QCOMPARE(contents(real), file);
        QVERIFY(QFileInfo(path).isSymLink());
    }

    void somethingElseInTheWay()
    {
        const QByteArray file = encoded(picture(), "png");
        const QString path = store().pathOf(store().add(file).name);
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkpath(path + "/inside"));
        QVERIFY(!store().add(file).error.isEmpty());
        QVERIFY(QFileInfo(path + "/inside").isDir());

        put(m_dir->filePath("file"), "x");
        QVERIFY(!PictureStore(m_dir->filePath("file/pictures")).add(file).error.isEmpty());
        QCOMPARE(contents(m_dir->filePath("file")), QByteArray("x"));
    }

    void missingFolders()
    {
        const QByteArray file = encoded(picture(), "png");
        QVERIFY(QDir(m_dir->path()).rmdir("boards"));
        for (const auto &added : {store().add(file), store().add(picture())}) {
            QVERIFY2(added.error.contains("missing"), qPrintable(added.error));
            QCOMPARE(added.name, QString());
        }
        QVERIFY(!QFileInfo::exists(m_dir->filePath("boards"))); // perhaps a drive that is not connected
        QVERIFY(!PictureStore(QString()).add(file).error.isEmpty());
        // The default folder is made when first needed.
        const PictureStore standard(m_dir->filePath("root/boards/pictures"));
        const auto added = standard.add(file);
        QCOMPARE(added.error, QString());
        QCOMPARE(contents(standard.pathOf(added.name)), file);
    }

    void readOnlyFolder()
    {
        NEEDS_RIGHTS();
        const QByteArray file = encoded(picture(), "png");
        const QString name = store().add(file).name;
        onsystem::Closed closed(folder());
        const auto known = store().add(file), other = store().add(encoded(picture(9, 9), "png"));
        closed.open();
        QCOMPARE(known.name, name); // nothing to write
        QVERIFY(!other.error.isEmpty());
        QCOMPARE(other.name, QString());
        QCOMPARE(files(), {name});
    }

    void fullDisk()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows has no limit on file sizes to stand in for a full disk");
#else
        const QByteArray file = encoded(picture(400, 400), "bmp");
        ::signal(SIGXFSZ, SIG_IGN);
        rlimit old{};
        ::getrlimit(RLIMIT_FSIZE, &old);
        rlimit small{100'000, old.rlim_max};
        QCOMPARE(::setrlimit(RLIMIT_FSIZE, &small), 0);
        const auto added = store().add(file);
        ::setrlimit(RLIMIT_FSIZE, &old);
        QVERIFY(!added.error.isEmpty());
        QCOMPARE(added.name, QString());
        QCOMPARE(files(), QStringList()); // nothing half written
        QCOMPARE(store().add(file).error, QString());
#endif
    }

    void addingFromManyThreads()
    {
        // The same ones everywhere, one of them damaged to begin with.
        QList<QByteArray> all;
        for (int i = 1; i <= 8; ++i)
            all.append(encoded(picture(20 + i, 20), "png"));
        const QString damaged = store().add(all[0]).name;
        put(store().pathOf(damaged), "damaged");
        std::atomic<int> failures = 0;
        {
            std::vector<std::thread> threads;
            for (int t = 0; t < 8; ++t)
                threads.emplace_back([&] {
                    for (const QByteArray &file : all) {
                        const auto added = store().add(file);
                        if (!added.error.isEmpty() || contents(store().pathOf(added.name)) != file)
                            ++failures;
                    }
                });
            for (std::thread &thread : threads)
                thread.join();
        }
        QCOMPARE(failures, 0);
        QCOMPARE(QDir(folder()).entryList(QDir::Files | QDir::Hidden).size(), 8);
    }

    void killedWhileAddingLeavesCompleteFiles()
    {
        for (int round = 0; round < 5; ++round) {
            QProcess child;
            child.start(QCoreApplication::applicationFilePath(), {"--add-forever", folder()});
            QVERIFY(child.waitForStarted());
            QTRY_VERIFY(files().size() > round * 5 + 5);
            QTest::qWait(round * 7);
            child.kill();
            QVERIFY(child.waitForFinished());
            QCOMPARE(child.exitStatus(), QProcess::CrashExit);
        }
        QStringList names = QDir(folder()).entryList(QDir::Files);
        names.removeIf([](const QString &name) { return name.startsWith(u'.'); }); // half written; Windows does not hide them
        QVERIFY(names.size() > 5);
        for (const QString &name : names) {
            QVERIFY(PictureStore::validName(name));
            const QString hash = QString::fromLatin1(QCryptographicHash::hash(contents(store().pathOf(name)), QCryptographicHash::Sha256).toHex().first(32));
            QCOMPARE(name.first(32), hash);
        }
    }

    void names()
    {
        const QString hash(32, u'a');
        QVERIFY(PictureStore::validName(hash + ".png"));
        QCOMPARE(store().pathOf(hash + ".png"), folder() + '/' + hash + ".png");
        for (const QString &bad : {QString(), hash, hash + ".PNG", hash + ".exe", hash + ".png\n", "../" + hash + ".png",
                                   hash.sliced(1) + ".png", hash.toUpper() + ".png", "/" + hash + ".png",
                                   hash + ".png/..", hash + QChar(0) + ".png", QString("../../x.png")}) {
            QVERIFY2(!PictureStore::validName(bad), qPrintable(bad));
            QCOMPARE(store().pathOf(bad), QString());
        }
    }

    void largePhotosAreQuickEnough()
    {
        const QByteArray file = encoded(picture(6000, 4000), "jpg");
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(store().add(file).size, QSize(6000, 4000));
        qInfo() << "a photo of 24 megapixels:" << timer.elapsed() << "ms";
        QVERIFY(timer.elapsed() < 5000);
    }
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc == 3 && QByteArray(argv[1]) == "--add-forever")
        return addForever(QString::fromLocal8Bit(argv[2]));
    TestPictureStore test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_picturestore.moc"
