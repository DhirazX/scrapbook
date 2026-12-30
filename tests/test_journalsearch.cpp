#include "onsystem.h"
#include "journal/journalsearch.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QTextCursor>
#include <QTextDocument>

using namespace scrapbook;

class TestJournalSearch : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;

    void write(const QString &day, const QByteArray &bytes)
    {
        QVERIFY(QDir(m_dir.path()).mkpath("journal/" + day));
        QFile file(path(day));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }
    QString path(const QString &day) const { return m_dir.filePath("journal/" + day + "/entry.md"); }
    QList<SearchHit> find(const QString &query) const { return searchJournal(m_dir.filePath("journal"), query); }

private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        QDir(m_dir.filePath("journal")).removeRecursively();
    }

    void newestFirstAndIgnoresCase()
    {
        write("2025-01-02", "Tea in the morning");
        write("2026-03-04", "no match here");
        write("2026-12-22", "more TEA");
        const auto hits = find("tea");
        QCOMPARE(hits.size(), 2);
        QCOMPARE(hits[0].date, QDate(2026, 12, 22));
        QCOMPARE(hits[1].date, QDate(2025, 1, 2));
        QCOMPARE(hits[0].position, 5);
        QCOMPARE(searchJournal(m_dir.filePath("journal"), "tea", 1).size(), 1);
    }

    void needsEveryWord()
    {
        write("2026-01-01", "red apple\ngreen pear");
        write("2026-01-02", "red pear only");
        const auto hits = find("  pear\tgreen ");
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits[0].date, QDate(2026, 1, 1));
        QCOMPARE(hits[0].snippet, QString("green pear"));
        QCOMPARE(hits[0].matchStart, 6);
    }

    void nothingToFind()
    {
        QVERIFY(searchJournal(m_dir.filePath("absent"), "x").isEmpty());
        write("2026-01-01", "text");
        QVERIFY(find("").isEmpty());
        QVERIFY(find(" \t ").isEmpty());
        QVERIFY(searchJournal(m_dir.filePath("journal"), "text", 0).isEmpty());
    }

    void skipsWhatIsNotAnEntry()
    {
        write("notes", "needle");
        write("2026-02-30", "needle");
        write("2026-1-1", "needle");
        write("2026-01-05", "needle \xff\xfe");
        write("2026-01-06", "needle");
        const onsystem::Closed closed(path("2026-01-06"), onsystem::Closed::Entirely);
        QVERIFY(closed.worked());
        write("2026-01-07", "needle");
        const auto hits = find("needle");
        // Root can read anything, so only expect the unreadable file to vanish for others.
        QVERIFY(!hits.isEmpty());
        QCOMPARE(hits[0].date, QDate(2026, 1, 7));
        QFile probe(path("2026-01-06"));
        if (!probe.open(QIODevice::ReadOnly))
            QCOMPARE(hits.size(), 1);
    }

    void positionsMatchTheEditor_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("query");
        QTest::newRow("windows line ends") << QByteArray("one\r\ntwo\r\n\r\nthree four") << "four";
        QTest::newRow("byte order mark") << QByteArray("\xef\xbb\xbfone two") << "two";
        QTest::newRow("emoji before") << QByteArray("🌧️🎉\nrain") << "rain";
        QTest::newRow("nepali") << QByteArray("आज राम्रो दिन थियो।") << "दिन";
        QTest::newRow("accents") << QByteArray("un CAFÉ noir") << "café";
        QTest::newRow("paragraph separator") << QByteArray("a\xe2\x80\xa9needle") << "needle";
    }
    void positionsMatchTheEditor()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, query);
        write("2026-01-01", bytes);
        const auto hits = find(query);
        QCOMPARE(hits.size(), 1);

        QTextDocument document;
        document.setPlainText(QString::fromUtf8(bytes));
        QTextCursor cursor(&document);
        cursor.setPosition(int(hits[0].position));
        cursor.setPosition(int(hits[0].position + hits[0].matchLength), QTextCursor::KeepAnchor);
        QCOMPARE(cursor.selectedText().toCaseFolded(), query.toCaseFolded());
        QCOMPARE(hits[0].snippet.mid(hits[0].matchStart, hits[0].matchLength).toCaseFolded(),
                 query.toCaseFolded());
    }

    void snippetsCutBetweenWords()
    {
        const QString text = "first line\n" + QString("before ").repeated(30) + "needle"
            + QString(" after").repeated(40) + "\nlast line";
        write("2026-01-01", text.toUtf8());
        const auto hit = find("needle").value(0);
        QVERIFY(hit.snippet.startsWith("…before "));
        QVERIFY(hit.snippet.endsWith(" after…"));
        QVERIFY(hit.snippet.size() < 150);
        QCOMPARE(hit.snippet.mid(hit.matchStart, hit.matchLength), QString("needle"));
    }

    void snippetsWithoutSpacesKeepWholeCharacters()
    {
        const QString family = "👩‍👩‍👧";
        const QString text = family.repeated(40) + "needle" + family.repeated(40);
        write("2026-01-01", text.toUtf8());
        const auto hit = find("needle").value(0);
        QCOMPARE(hit.snippet.mid(hit.matchStart, hit.matchLength), QString("needle"));
        QString rest = hit.snippet;
        rest.remove(family).remove("needle").remove("…");
        QCOMPARE(rest, QString());
    }

    void stops()
    {
        write("2026-01-01", "needle");
        std::stop_source source;
        source.request_stop();
        QVERIFY(searchJournal(m_dir.filePath("journal"), "needle", 200, source.get_token()).isEmpty());
    }

    void tenYears()
    {
        const QByteArray body = QByteArray("some ordinary words about the day ").repeated(50);
        const QDate first(2017, 1, 1);
        for (int i = 0; i < 3650; ++i)
            write(first.addDays(i).toString("yyyy-MM-dd"), body + (i == 0 ? "needle" : ""));
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(find("needle").size(), 1);
        qInfo() << "3,650 entries, rare word:" << timer.restart() << "ms";
        QCOMPARE(find("ordinary").size(), 200);
        qInfo() << "3,650 entries, common word, first 200:" << timer.elapsed() << "ms";
    }
};

QTEST_GUILESS_MAIN(TestJournalSearch)
#include "test_journalsearch.moc"
