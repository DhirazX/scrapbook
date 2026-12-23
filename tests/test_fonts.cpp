#include "common/fonts.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QRawFont>
#include <QTest>

using namespace scrapbook;

class TestFonts : public QObject
{
    Q_OBJECT

private slots:
    // Must come first. Fonts get their ids in the order they are added, from 0.
    void onlyWhatIsAskedForIsLoaded()
    {
        QCOMPARE(fontFamily(Settings::Handwriting), QStringLiteral("Excalifont"));
        QCOMPARE(fontFamily(Settings::Handwriting), QStringLiteral("Excalifont"));
        QCOMPARE(QFontDatabase::applicationFontFamilies(0), QStringList{QStringLiteral("Excalifont")});
        QVERIFY(QFontDatabase::applicationFontFamilies(1).isEmpty());
    }

    void aSampleLoadsOneFile()
    {
        QCOMPARE(previewFamily(Settings::Serif), QStringLiteral("Liberation Serif"));
        QCOMPARE(previewFamily(Settings::Serif), QStringLiteral("Liberation Serif"));
        QCOMPARE(QFontDatabase::applicationFontFamilies(1), QStringList{QStringLiteral("Liberation Serif")});
        QVERIFY(QFontDatabase::applicationFontFamilies(2).isEmpty());
    }

    void everyFaceLoadsUnderItsName_data()
    {
        QTest::addColumn<QString>("family");
        QTest::addColumn<bool>("bold");
        QTest::addColumn<bool>("italic");
        const QString serif = QStringLiteral("Liberation Serif"), nerd = QStringLiteral("FantasqueSansM Nerd Font");
        QTest::newRow("Excalifont-Regular") << QStringLiteral("Excalifont") << false << false;
        QTest::newRow("LiberationSerif-Regular") << serif << false << false;
        QTest::newRow("LiberationSerif-Bold") << serif << true << false;
        QTest::newRow("LiberationSerif-Italic") << serif << false << true;
        QTest::newRow("LiberationSerif-BoldItalic") << serif << true << true;
        QTest::newRow("FantasqueSansMNerdFont-Regular") << nerd << false << false;
        QTest::newRow("FantasqueSansMNerdFont-Bold") << nerd << true << false;
        QTest::newRow("FantasqueSansMNerdFont-Italic") << nerd << false << true;
        QTest::newRow("FantasqueSansMNerdFont-BoldItalic") << nerd << true << true;
    }
    // From the file itself, since the machine may have the same fonts installed.
    void everyFaceLoadsUnderItsName()
    {
        QFETCH(QString, family);
        QFETCH(bool, bold);
        QFETCH(bool, italic);
        const QRawFont font(QStringLiteral(":/assets/fonts/%1.ttf").arg(QString::fromLatin1(QTest::currentDataTag())), 20);
        QVERIFY(font.isValid());
        QCOMPARE(font.familyName(), family);
        QCOMPARE(font.weight() >= QFont::Bold, bold);
        QCOMPARE(font.style() == QFont::StyleItalic, italic);
        QVERIFY(font.supportsCharacter(u'a'));
    }

    void choicesHaveTheirFamily()
    {
        QCOMPARE(fontFamily(Settings::Serif), QStringLiteral("Liberation Serif"));
        QCOMPARE(fontFamily(Settings::NerdFont), QStringLiteral("FantasqueSansM Nerd Font"));
        for (int id = 0; id < 9; ++id)
            QVERIFY(!QFontDatabase::applicationFontFamilies(id).isEmpty());
        QVERIFY(QFontDatabase::applicationFontFamilies(9).isEmpty()); // each file once
        for (const auto choice : {Settings::Handwriting, Settings::Serif, Settings::NerdFont})
            QCOMPARE(QFontInfo(QFont(fontFamily(choice))).family(), fontFamily(choice));
    }
};

QTEST_MAIN(TestFonts)
#include "test_fonts.moc"
