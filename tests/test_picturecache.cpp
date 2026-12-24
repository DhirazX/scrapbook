#include "board/picturecache.h"

#include <QFile>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace scrapbook;

class TestPictureCache : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;

    QString add(int number, QSize size, const char *type = "png", QColor color = Qt::red)
    {
        const QString name = QStringLiteral("%1.%2").arg(number, 32, 16, QLatin1Char('0')).arg(QLatin1String(type));
        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        image.fill(color);
        return image.save(m_dir->filePath(name)) ? name : QString();
    }
    static QSize shown(PictureCache &cache, const QString &name, QSizeF size)
    {
        cache.want({{name, size}});
        if (!QTest::qWaitFor([&] { return cache.hasReady(); }))
            return {};
        return cache.take(std::numeric_limits<qint64>::max())->image.size();
    }

private slots:
    void init() { m_dir = std::make_unique<QTemporaryDir>(); }

    void readsOnlyWhatIsNeeded()
    {
        for (const char *type : {"png", "jpg"}) {
            const QString name = add(1, {1600, 1200}, type);
            PictureCache cache(m_dir->path());
            QCOMPARE(shown(cache, name, {300, 225}), QSize(400, 300));
            QCOMPARE(shown(cache, name, {900, 675}), QSize(1600, 1200)); // zoomed in
            cache.want({{name, {5000, 4000}}}); // there is no more to see
            QTest::qWait(50);
            QVERIFY(!cache.hasReady());
            QCOMPARE(shown(cache, name, {100, 75}), QSize(100, 75)); // and out again
        }
    }
    void neverLargerThanATexture()
    {
        PictureCache cache(m_dir->path());
        QCOMPARE(shown(cache, add(1, {10000, 20}), {10000, 20}), QSize(5000, 10));
    }
    void seeThroughOrRounded()
    {
        PictureCache cache(m_dir->path());
        for (const bool glass : {false, true}) {
            const QString name = add(glass, {400, 400}, "png", glass ? QColor(255, 0, 0, 100) : QColor(Qt::red));
            cache.want({{name, {400, 400}}});
            QTRY_VERIFY(cache.hasReady());
            const auto ready = cache.take(1 << 30);
            QCOMPARE(ready->seeThrough, glass);
            QCOMPARE(qAlpha(ready->image.pixel(0, 0)), glass ? 100 : 0);
            QCOMPARE(qAlpha(ready->image.pixel(200, 0)), glass ? 100 : 255);
        }
    }
    void missingAndBroken()
    {
        const QString broken = add(1, {10, 10}), missing = QStringLiteral("f").repeated(32) + QStringLiteral(".png");
        QFile file(m_dir->filePath(broken));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("not a picture") > 0);
        file.close();
        PictureCache cache(m_dir->path());
        cache.want({{broken, {10, 10}}, {missing, {10, 10}}});
        QTRY_VERIFY(!cache.problem(broken).isEmpty() && !cache.problem(missing).isEmpty());
        QVERIFY(cache.problem(broken) != cache.problem(missing));
        QVERIFY(cache.take(0)->image.isNull());
        cache.want({}); // tried again the next time
        QVERIFY(!cache.holds(missing));
    }
    void staysInItsBudget()
    {
        QList<PictureCache::Want> wants;
        for (int i = 0; i < 12; ++i)
            wants.append({add(i, {512, 512}), {512, 512}}); // 1.3 MB each, 16 in all
        constexpr qint64 budget = 6 << 20;
        PictureCache cache(m_dir->path(), budget);
        QSignalSpy changes(&cache, &PictureCache::changed);
        const auto settle = [&] {
            do {
                changes.clear();
                cache.want(wants);
                while (cache.take(1 << 30)) {}
            } while (changes.wait(300));
        };
        settle();
        // No picture is made smaller than 64 KB for it.
        QVERIFY2(cache.bytes() <= budget + 12 * (64 << 10), qPrintable(QString::number(cache.bytes())));
        for (const auto &want : std::as_const(wants))
            QVERIFY(cache.holds(want.name)); // all there, the last ones less sharp
        wants.clear();
        settle();
        QVERIFY(cache.bytes() <= budget / 4);
    }
    void goneWhileReading()
    {
        QList<PictureCache::Want> wants;
        for (int i = 0; i < 6; ++i)
            wants.append({add(i, {1000, 1000}), {500, 500}});
        for (int i = 0; i < 5; ++i) {
            PictureCache cache(m_dir->path());
            cache.want(wants);
            QTest::qWait(i * 3);
            cache.want({});
            cache.want(wants);
        }
        QCoreApplication::processEvents(); // nothing arrives for the ones that are gone
    }
};

QTEST_MAIN(TestPictureCache)
#include "test_picturecache.moc"
