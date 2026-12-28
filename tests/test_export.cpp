#include "export/exportfile.h"

#include "board/picturestore.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>

using namespace scrapbook;

class TestExport : public QObject
{
    Q_OBJECT
    QTemporaryDir m_dir;

    static QByteArray read(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    static Element rect(QPointF at, QSizeF size, Element::Color color = Element::Red, bool filled = false)
    {
        Element e;
        e.id = newElementId();
        e.type = Element::Rect;
        e.pos = at;
        e.size = size;
        e.color = color;
        e.filled = filled;
        e.seed = 7;
        return e;
    }
    ExportJob job(ExportWhat what, ExportFormat format)
    {
        ExportJob j;
        j.what = what;
        j.format = format;
        j.name = QString::fromLatin1(QTest::currentTestFunction());
        j.folder = m_dir.path();
        j.notes = QStringLiteral("# Plan\n- [x] **buy** milk\n- [ ] call\n\nsee [[Trip]] and [site](http://a.b/c)");
        j.elements = {rect({-500, 40}, {200, 100})};
        const QList<QColor> palette{Qt::black, Qt::red, Qt::yellow, Qt::green, Qt::blue, Qt::magenta};
        j.writing = {QStringLiteral("sans"), 22, Qt::black, Qt::gray, Qt::red};
        j.drawing = {palette, QStringLiteral("sans"), m_dir.filePath(QStringLiteral("pictures"))};
        return j;
    }
    static int count(const QImage &image, const std::function<bool(QColor)> &is)
    {
        int n = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                n += is(image.pixelColor(x, y));
        return n;
    }

private slots:
    void signsAreGone_data()
    {
        QTest::addColumn<QString>("markdown");
        QTest::addColumn<QString>("plain");
        QTest::newRow("heading") << "## A **b** c" << "A b c\n";
        QTest::newRow("lines stay") << "one\ntwo\n\nthree\n\n" << "one\ntwo\n\nthree\n";
        QTest::newRow("tasks") << "- [ ] a\n- [x] ~~b~~\n  - c" << "[ ] a\n[x] b\n  • c\n";
        QTest::newRow("numbers") << "1. a\n12) b" << "1. a\n12) b\n";
        QTest::newRow("quote") << "> *so* it is" << "    so it is\n";
        QTest::newRow("rule") << "a\n---\nb" << "a\n----------\nb\n";
        QTest::newRow("empty heading is no rule") << "a\n# \nb" << "a\n\nb\n";
        QTest::newRow("code is left alone") << "```\n**x** - [ ] y\n\n# z\n```\n`**k**`" << "**x** - [ ] y\n\n# z\n**k**\n";
        QTest::newRow("links") << "[[Trip]] [a](http://b)" << "Trip a (http://b)\n";
        QTest::newRow("bold link") << "[**a**](http://b)" << "a (http://b)\n";
        QTest::newRow("not signs") << "2 * 3 * 4, a_b_c, #tag" << "2 * 3 * 4, a_b_c, #tag\n";
        QTest::newRow("nepali and emoji") << "**नमस्ते** 🙂" << "नमस्ते 🙂\n";
        QTest::newRow("nothing") << "\n\n" << "";
    }
    void signsAreGone()
    {
        QFETCH(QString, markdown);
        QFETCH(QString, plain);
        QCOMPARE(plainText(markdown), plain);
    }

    void markdownIsExactlyTheNotes()
    {
        const auto done = exportPage(job(ExportWhat::Writing, ExportFormat::Markdown));
        QCOMPARE(done.error, QString());
        QCOMPARE(read(done.path), job({}, {}).notes.toUtf8() + "\n");
    }

    void nothingIsReplaced()
    {
        auto j = job(ExportWhat::Writing, ExportFormat::Markdown);
        const QString first = exportPage(j).path;
        const QByteArray before = read(first);
        j.notes = QStringLiteral("other");
        const auto second = exportPage(j);
        QCOMPARE(QFileInfo(second.path).fileName(), QStringLiteral("nothingIsReplaced (2).md"));
        QCOMPARE(read(first), before);
        QCOMPARE(read(second.path), "other\n");
    }

    void bothAsMarkdownIsAFolder()
    {
        const auto j = job(ExportWhat::Both, ExportFormat::Markdown);
        const auto one = exportPage(j), two = exportPage(j);
        QCOMPARE(one.error, QString());
        QCOMPARE(QDir(one.path).entryList(QDir::Files), (QStringList{"bothAsMarkdownIsAFolder.md", "drawing.png"}));
        QVERIFY(read(one.path + "/bothAsMarkdownIsAFolder.md").endsWith("\n![drawing](drawing.png)\n"));
        QVERIFY(!QImage(one.path + "/drawing.png").isNull());
        QVERIFY(two.path != one.path);
    }

    void aPictureShowsAllOfTheDrawing()
    {
        auto j = job(ExportWhat::Drawing, ExportFormat::Picture);
        const auto isRed = [](QColor c) { return c.red() > 200 && c.green() < 90 && c.alpha() > 200; };
        const QImage clear(exportPage(j).path);
        QVERIFY(clear.hasAlphaChannel());
        QCOMPARE(clear.pixelColor(0, 0).alpha(), 0);
        QVERIFY(clear.width() > 400 && clear.width() < 700); // 200 units and a margin, twice as sharp
        QVERIFY(count(clear, isRed) > 1000);
        // Nothing touches the edge.
        for (int x = 0; x < clear.width(); ++x)
            QVERIFY(clear.pixelColor(x, 0).alpha() == 0 && clear.pixelColor(x, clear.height() - 1).alpha() == 0);
        j.paper = Qt::white;
        const QImage onPaper(exportPage(j).path);
        QCOMPARE(onPaper.pixelColor(0, 0), QColor(Qt::white));
    }

    void bothSideBySide()
    {
        auto j = job(ExportWhat::Both, ExportFormat::Picture);
        j.paper = Qt::white;
        const QImage image(exportPage(j).path);
        const int middle = (700 + 96) * 2;
        QVERIFY(image.width() > middle);
        const auto dark = [](QColor c) { return c.lightness() < 60; };
        const auto isRed = [](QColor c) { return c.red() > 200 && c.green() < 90; };
        QVERIFY(count(image.copy(0, 0, middle, image.height()), dark) > 300);
        QCOMPARE(count(image.copy(middle, 0, image.width() - middle, image.height()), dark), 0);
        QVERIFY(count(image.copy(middle, 0, image.width() - middle, image.height()), isRed) > 1000);
    }

    void aHugeDrawingStaysAPicture()
    {
        auto j = job(ExportWhat::Drawing, ExportFormat::Picture);
        j.elements = {rect({0, 0}, {200, 100}), rect({60000, 30000}, {200, 100})};
        const auto done = exportPage(j);
        QCOMPARE(done.error, QString());
        const QImage image(done.path);
        QVERIFY(!image.isNull() && qint64(image.width()) * image.height() < 60'000'000);
    }

    void pdfHasThePagesItNeeds()
    {
        const auto pages = [](const QByteArray &pdf) { return pdf.count("/Type /Page\n"); };
        auto j = job(ExportWhat::Both, ExportFormat::Pdf);
        j.paper = Qt::white;
        const QByteArray two = read(exportPage(j).path);
        QVERIFY(two.startsWith("%PDF-"));
        QCOMPARE(pages(two), 2);
        j.what = ExportWhat::Drawing;
        QCOMPARE(pages(read(exportPage(j).path)), 1);
        j.what = ExportWhat::Writing;
        j.notes = QStringLiteral("line\n").repeated(100);
        QVERIFY(pages(read(exportPage(j).path)) >= 3);
    }

    void pagesHoldEveryRowOnce()
    {
        const WritingLook look{QStringLiteral("sans"), 22, Qt::black, Qt::gray, Qt::red};
        QString notes = QStringLiteral("line\n").repeated(8) + QStringLiteral("# Head\n\n") + QStringLiteral("line\n").repeated(30);
        const Writing writing(notes, look, 600, 38);
        QCOMPARE(writing.rows(), 40);
        QCOMPARE(writing.pages(10), (QList<int>{0, 8, 18, 28, 38})); // the heading goes along
        const Writing heads(QStringLiteral("# h\n").repeated(30), look, 600, 38); // must not go on for ever
        QCOMPARE(heads.pages(10), (QList<int>{0, 10, 20}));
        QCOMPARE(Writing(QString(), look, 600, 38).pages(10), QList<int>());
    }

    void svgIsWellFormed()
    {
        auto j = job(ExportWhat::Drawing, ExportFormat::Svg);
        j.name = QStringLiteral("a <b> & \"c\"");
        QImage photo(300, 200, QImage::Format_RGB32);
        photo.fill(Qt::blue);
        Element picture = rect({0, 0}, {300, 200});
        picture.type = Element::Picture;
        picture.picture = PictureStore(j.drawing.pictureFolder).add(photo).name;
        QVERIFY(!picture.picture.isEmpty());
        Element text = rect({10, 10}, {100, 40});
        text.type = Element::Text;
        text.text = QStringLiteral("hi <there>");
        j.elements += {picture, text, rect({0, 0}, {50, 50}, Element::Blue, true)};
        const auto done = exportPage(j);
        QCOMPARE(done.error, QString());
        const QByteArray svg = read(done.path);
        QXmlStreamReader xml(svg);
        int images = 0;
        while (!xml.atEnd())
            images += xml.readNext() == QXmlStreamReader::StartElement && xml.name() == u"image";
        QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
        QCOMPARE(images, 1);
        QVERIFY(svg.contains("data:image/png;base64,"));
        QVERIFY(!svg.contains("nan") && !svg.contains("<text"));
        // And the picture is there when painted, too.
        j.format = ExportFormat::Picture;
        QVERIFY(count(QImage(exportPage(j).path), [](QColor c) { return c == QColor(Qt::blue); }) > 50000);
    }

    void textIsWhereItBelongs()
    {
        auto j = job(ExportWhat::Drawing, ExportFormat::Picture);
        Element text = rect({300, 200}, {120, 80}, Element::Blue);
        text.type = Element::Text;
        text.text = QStringLiteral("HHHH\nHHHH");
        j.elements = {rect({0, 0}, {10, 10}), text}; // 0, 0 is 48 + 8.5 or so from the corner
        const QImage image(exportPage(j).path);
        const auto isBlue = [](QColor c) { return c.blue() > 200 && c.red() < 60 && c.alpha() > 200; };
        const int all = count(image, isBlue);
        const QRect first(2 * 350, 2 * 250, 2 * 130, 2 * 38), second = first.translated(0, 2 * 38);
        QVERIFY2(all > 600, qPrintable(QString::number(all)));
        QVERIFY(count(image.copy(first), isBlue) > all / 4);
        QVERIFY(count(image.copy(second), isBlue) > all / 4);
        j.format = ExportFormat::Svg;
        QVERIFY(read(exportPage(j).path).contains("<path transform=\"translate(300 200)\" fill=\"#0000ff\" d=\"M"));
    }

    void aMissingPictureIsNoProblem()
    {
        auto j = job(ExportWhat::Drawing, ExportFormat::Pdf);
        j.elements.first().type = Element::Picture;
        j.elements.first().picture = QString(32, u'a') + ".png";
        QCOMPARE(exportPage(j).error, QString());
        j.format = ExportFormat::Svg;
        QCOMPARE(exportPage(j).error, QString());
    }

    void problemsAreSaid()
    {
        auto j = job(ExportWhat::Writing, ExportFormat::Pdf);
        j.folder = m_dir.filePath(QStringLiteral("gone"));
        QVERIFY(!exportPage(j).error.isEmpty());
        QVERIFY(!QFileInfo::exists(j.folder)); // perhaps a drive that is not plugged in
        j.mayMakeFolder = true;
        QCOMPARE(exportPage(j).error, QString());
        j = job(ExportWhat::Drawing, ExportFormat::Pdf);
        j.elements.clear();
        QVERIFY(!exportPage(j).error.isEmpty());
    }

    void namesFitAnyDisk()
    {
        QCOMPARE(fileNameFor(QStringLiteral("a/b: c?")), QStringLiteral("a b c"));
        QCOMPARE(fileNameFor(QStringLiteral("../..")), QStringLiteral("page"));
        QCOMPARE(fileNameFor(QStringLiteral("  \n ")), QStringLiteral("page"));
        QVERIFY(fileNameFor(QStringLiteral("न").repeated(120)).toUtf8().size() <= 200);
        QCOMPARE(fileNameFor(QStringLiteral("Wednesday evening")), QStringLiteral("Wednesday evening"));
    }
};

QTEST_MAIN(TestExport)
#include "test_export.moc"
