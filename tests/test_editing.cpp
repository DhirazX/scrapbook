#include <QFontMetricsF>
#include "journal/linktext.h"
#include "journal/listediting.h"
#include "journal/markdownhighlighter.h"

#include <QTest>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>

using namespace scrapbook;

// In test texts "|" is the caret; "[[" and "]]" are the selection's ends.
class TestEditing : public QObject
{
    Q_OBJECT

    static constexpr int kLineHeight = 38;

    struct Editor {
        QTextDocument doc;
        QTextCursor cursor;
        QString original;

        explicit Editor(QString marked)
        {
            const auto open = marked.indexOf(QStringLiteral("[["));
            marked.remove(QStringLiteral("[["));
            const auto close = marked.indexOf(QStringLiteral("]]"));
            marked.remove(QStringLiteral("]]"));
            const auto caret = marked.indexOf(u'|');
            marked.remove(u'|');
            original = marked;
            doc.setUndoRedoEnabled(false);
            doc.setPlainText(marked);
            cursor = QTextCursor(&doc);
            QTextBlockFormat format;
            format.setLineHeight(kLineHeight, QTextBlockFormat::FixedHeight);
            cursor.select(QTextCursor::Document);
            cursor.mergeBlockFormat(format);
            doc.setUndoRedoEnabled(true);
            cursor.setPosition(int(open >= 0 ? open : caret));
            if (open >= 0)
                cursor.setPosition(int(close), QTextCursor::KeepAnchor);
        }
        QString marked() const
        {
            QString text = doc.toPlainText();
            return text.insert(cursor.position(), u'|');
        }
    };

    static bool apply(const QString &key, QTextCursor &cursor)
    {
        if (key == u"return")
            return handleReturn(cursor);
        if (key == u"tick")
            return handleTick(cursor);
        return key == u"tab" ? handleIndent(cursor) : handleOutdent(cursor);
    }

private slots:
    void handled_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("before");
        QTest::addColumn<QString>("after");
        const auto row = [](const char *name, const char *key, const char *before, const char *after) {
            QTest::newRow(name) << QString::fromUtf8(key) << QString::fromUtf8(before) << QString::fromUtf8(after);
        };
        row("dash", "return", "- tea|", "- tea\n- |");
        row("star", "return", "* tea|", "* tea\n* |");
        row("plus", "return", "+ tea|", "+ tea\n+ |");
        row("indented", "return", "- a\n  - b|", "- a\n  - b\n  - |");
        row("tab indented", "return", "- a\n\t- b|", "- a\n\t- b\n\t- |");
        row("split", "return", "- one| two", "- one\n- |two");
        row("caret at content start", "return", "- |tea", "- \n- |tea");
        row("numbered", "return", "1. a|", "1. a\n2. |");
        row("numbered paren", "return", "7) a|", "7) a\n8) |");
        row("renumber", "return", "1. a|\n2. b\n3. c", "1. a\n2. |\n3. b\n4. c");
        row("renumber past children", "return", "1. a|\n   - x\n2. b", "1. a\n2. |\n   - x\n3. b");
        row("renumber stops at other list", "return", "1. a|\n2) b", "1. a\n2. |\n2) b");
        row("renumber stops at text", "return", "1. a|\ntext\n2. b", "1. a\n2. |\ntext\n2. b");
        row("loose list", "return", "1. a|\n\n2. b", "1. a\n2. |\n\n3. b");
        row("separate list after blank", "return", "1. a\n2. b|\n\n1. c", "1. a\n2. b\n3. |\n\n1. c");
        row("wider number keeps children nested", "return", "8. a|\n9. b\n   - x", "8. a\n9. |\n10. b\n    - x");
        row("renumber skips code", "return", "1. a|\n2. b\n   ```\n   3. no\n   ```\n3. c",
            "1. a\n2. |\n3. b\n   ```\n   3. no\n   ```\n4. c");
        row("checked box", "return", "- [x] done|", "- [x] done\n- [ ] |");
        row("numbered box", "return", "1. [ ] a|", "1. [ ] a\n2. [ ] |");
        row("quote", "return", "> hi|", "> hi\n> |");
        row("list in quote", "return", "> - hi|", "> - hi\n> - |");
        row("empty ends", "return", "- a\n- |", "- a\n|");
        row("empty box ends", "return", "- [ ] |", "|");
        row("empty box without space", "return", "- [ ]|", "|");
        row("empty number ends", "return", "1. a\n2. |", "1. a\n|");
        row("empty quote ends", "return", "> a\n> |", "> a\n|");
        row("empty nested quote", "return", "> > |", "> |");
        row("empty item in quote", "return", "> - |", "> |");
        row("empty nested outdents", "return", "- a\n  - b\n  - |", "- a\n  - b\n- |");
        row("empty nested takes parent marker", "return", "1. a\n   - |\n2. b", "1. a\n2. |\n3. b");
        row("empty orphan ends", "return", "  - |", "|");
        row("selection in line", "return", "- one[[ two]] three", "- one\n- |three");
        row("selection across lines", "return", "1. o[[ne\n2. t]]wo\n3. c", "1. o\n2. |wo\n3. c");
        row("nepali", "return", "- आज राम्रो| दिन", "- आज राम्रो\n- |दिन");
        row("emoji", "return", "- 🌱 plants|", "- 🌱 plants\n- |");
        row("after code block", "return", "```\nx\n```\n- a|", "```\nx\n```\n- a\n- |");
        row("one-line backticks are not a fence", "return", "```x```\n- a|", "```x```\n- a\n- |");

        row("tab", "tab", "- a\n- b|", "- a\n  - b|");
        row("tab under number", "tab", "1. a\n- b|", "1. a\n   - b|");
        row("tab under wide number", "tab", "10. a\n- b|", "10. a\n    - b|");
        row("tab restarts numbers", "tab", "1. a\n2. b|\n3. c", "1. a\n   1. b|\n2. c");
        row("tab joins numbers", "tab", "1. a\n   1. x\n2. b|", "1. a\n   1. x\n   2. b|");
        row("tab takes children", "tab", "- a\n- b|\n  - c\n- d", "- a\n  - b|\n    - c\n- d");
        row("tab first item", "tab", "- a|", "- a|");
        row("tab already nested", "tab", "- a\n  - b|", "- a\n  - b|");
        row("tab in quote", "tab", "> - a\n> - b|", "> - a\n>   - b|");
        row("tab empty item", "tab", "- a\n- |", "- a\n  - |");
        row("tab several", "tab", "- a\n[[- b\n- c]]\n- d", "- a\n  - b\n  - c|\n- d");
        row("tab several numbered", "tab", "1. a\n[[2. b\n3. c]]\n4. d", "1. a\n   1. b\n   2. c|\n2. d");
        row("tab excludes line at selection end", "tab", "- a\n[[- b\n]]- c", "- a\n  - b\n|- c");
        row("outdent", "outdent", "- a\n  - b|", "- a\n- b|");
        row("outdent numbered", "outdent", "1. a\n   1. b|\n2. c", "1. a\n2. b|\n3. c");
        row("outdent leaves siblings", "outdent", "1. a\n   1. b|\n   2. c", "1. a\n2. b|\n   1. c");
        row("outdent several", "outdent", "- a\n[[  - b\n  - c]]", "- a\n- b\n- c|");
        row("outdent orphan", "outdent", "   - a|", "- a|");
        row("outdent top level", "outdent", "- a|", "- a|");
        row("outdent tabs", "outdent", "- a\n\t- b|", "- a\n- b|");
        row("tab box", "tab", "- [ ] a\n- [x] b|", "- [ ] a\n  - [x] b|");
        row("outdent box", "outdent", "- [ ] a\n  - [x] b|", "- [ ] a\n- [x] b|");

        row("tick", "tick", "- [ ] milk|", "- [x] milk|");
        row("untick", "tick", "* [X] mi|lk", "* [ ] mi|lk");
        row("tick numbered in quote", "tick", "> 1. [ ] a|", "> 1. [x] a|");
        row("tick before the sign", "tick", "+ [| ] a", "+ [|x] a");
        row("tick after the sign", "tick", "+ [x|] a", "+ [ |] a");
        row("tick item", "tick", "  - mi|lk", "  - [ ] mi|lk");
        row("tick text", "tick", "mi|lk", "- [ ] mi|lk");
        row("tick nothing", "tick", "a\n|", "a\n- [ ] |");
        row("tick link", "tick", "- [x](u)|", "- [ ] [x](u)|");
    }

    void handled()
    {
        QFETCH(QString, key);
        QFETCH(QString, before);
        QFETCH(QString, after);
        for (const bool highlighted : {false, true}) {
            Editor e(before);
            MarkdownHighlighter highlighter;
            if (highlighted) {
                highlighter.setDocument(&e.doc);
                highlighter.rehighlight();
            }
            QVERIFY(apply(key, e.cursor));
            QCOMPARE(e.marked(), after);
            for (QTextBlock b = e.doc.begin(); b.isValid(); b = b.next())
                QCOMPARE(b.blockFormat().lineHeight(), qreal(kLineHeight));

            const QString result = e.doc.toPlainText();
            if (result == e.original) {
                QVERIFY(!e.doc.isUndoAvailable());
                continue;
            }
            e.doc.undo();
            QCOMPARE(e.doc.toPlainText(), e.original);
            QVERIFY(!e.doc.isUndoAvailable()); // it was a single step
            e.doc.redo();
            QCOMPARE(e.doc.toPlainText(), result);
        }
    }

    void ignored_data()
    {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("text");
        const auto row = [](const char *name, const char *key, const char *text) {
            QTest::newRow(name) << QString::fromUtf8(key) << QString::fromUtf8(text);
        };
        row("plain", "return", "hello|");
        row("empty document", "return", "|");
        row("before marker", "return", "|- a");
        row("inside marker", "return", "-| a");
        row("before box", "return", "- |[ ] a");
        row("rule", "return", "---|");
        row("spaced rule", "return", "- - -|");
        row("star rule", "return", "* * *|");
        row("bold", "return", "**bold**|");
        row("no space", "return", "-a|");
        row("decimal", "return", "3.14|");
        row("heading", "return", "# a|");
        row("in code", "return", "```\n- a|\n```");
        row("in unclosed code", "return", "```cpp\n- a|");
        row("selection into code", "return", "- a[[b\n```\nx]]\n```");
        row("tab plain", "tab", "hello|");
        row("tab in code", "tab", "```\n- a\n- b|\n```");
        row("tab rule", "tab", "- - -|");
        row("outdent plain", "outdent", "  hello|");
        row("outdent in code", "outdent", "```\n- a\n  - b|\n```");
        row("tick in code", "tick", "```\n- [ ] a|\n```");
        row("tick heading", "tick", "# a|");
        row("tick quote", "tick", "> a|");
        row("tick rule", "tick", "---|");
    }

    void ignored()
    {
        QFETCH(QString, key);
        QFETCH(QString, text);
        for (const bool highlighted : {false, true}) {
            Editor e(text);
            MarkdownHighlighter highlighter;
            if (highlighted) {
                highlighter.setDocument(&e.doc);
                highlighter.rehighlight();
            }
            const int position = e.cursor.position();
            const int anchor = e.cursor.anchor();
            QVERIFY(!apply(key, e.cursor));
            QCOMPARE(e.doc.toPlainText(), e.original);
            QCOMPARE(e.cursor.position(), position);
            QCOMPARE(e.cursor.anchor(), anchor);
            QVERIFY(!e.doc.isUndoAvailable());
        }
    }

    void typingAList()
    {
        Editor e(QStringLiteral("|"));
        e.cursor.insertText(QStringLiteral("1. one"));
        QVERIFY(handleReturn(e.cursor));
        e.cursor.insertText(QStringLiteral("two"));
        QVERIFY(handleReturn(e.cursor));
        QVERIFY(handleIndent(e.cursor));
        e.cursor.insertText(QStringLiteral("nested"));
        QVERIFY(handleReturn(e.cursor));
        QVERIFY(handleReturn(e.cursor));
        QVERIFY(handleReturn(e.cursor));
        e.cursor.insertText(QStringLiteral("done"));
        QCOMPARE(e.doc.toPlainText(), QStringLiteral("1. one\n2. two\n   1. nested\ndone"));
        while (e.doc.isUndoAvailable())
            e.doc.undo();
        QCOMPARE(e.doc.toPlainText(), QString());
        while (e.doc.isRedoAvailable())
            e.doc.redo();
        QCOMPARE(e.doc.toPlainText(), QStringLiteral("1. one\n2. two\n   1. nested\ndone"));
    }

    void wrappedItem()
    {
        Editor e(u"- " + QStringLiteral("long words ").repeated(40) + u'|');
        e.doc.setTextWidth(200);
        QVERIFY(e.doc.size().height() > 5 * kLineHeight);
        QVERIFY(handleReturn(e.cursor));
        QCOMPARE(e.doc.blockCount(), 2);
        QCOMPARE(e.cursor.block().text(), QStringLiteral("- "));
    }

    // Live: signs take no room, but for those around the caret.
    void signsHide_data()
    {
        QTest::addColumn<QString>("text"); // | is the caret
        QTest::addColumn<QString>("seen");
        const auto row = [](const char *name, const char *text, const char *seen) {
            QTest::newRow(name) << QString::fromUtf8(text) << QString::fromUtf8(seen);
        };
        row("heading", "## Title|", "Title");
        row("heading begun", "## |", "## ");
        row("heading at its start", "## |Title", "## Title");
        row("bold", "a **b** c|", "a b c");
        row("in bold", "a **b|** *c*", "a **b** c");
        row("beside bold", "a **b**| *c*", "a **b** c");
        row("in both", "**bold *b|oth* x**", "**bold *both* x**");
        row("code", "a `*b*` |", "a *b* ");
        row("link", "[words](http://a.b) |", "words ");
        row("in link", "[wor|ds](http://a.b)", "[words](http://a.b)");
        row("strike", "~~a~~ |", "a ");
        row("quote", "> said|", "said");
        row("rule", "---\n|", "");
        row("on a rule", "--|-", "---");
        row("fence", "```sh\n# x\n```\n|", "\n# x\n");
        row("no signs", "2 * 3 * 4 snake_case_x|", "2 * 3 * 4 snake_case_x");
        row("no caret", "# **a**", "a");
    }
    void signsHide()
    {
        QFETCH(QString, text);
        QFETCH(QString, seen);
        const int caret = int(text.indexOf(u'|'));
        text.remove(u'|');
        QTextDocument doc(text);
        MarkdownHighlighter highlighter;
        highlighter.setLive(true);
        highlighter.setDocument(&doc);
        highlighter.rehighlight();
        const auto visible = [&] {
            QString found;
            for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
                QString line = block.text();
                for (const auto &range : block.layout()->formats()) {
                    if (range.format.intProperty(QTextFormat::FontPixelSize) == 1) {
                        for (int i = range.start; i < range.start + range.length; ++i)
                            line[i] = QChar(0);
                    }
                }
                found += line.remove(QChar(0)) + u'\n';
            }
            return found.chopped(1);
        };
        highlighter.setCaret(caret);
        QCOMPARE(visible().trimmed(), seen.trimmed());
        const QString once = visible();
        highlighter.setCaret(-1); // and back
        highlighter.setCaret(caret);
        QCOMPARE(visible(), once);
        QCOMPARE(doc.toPlainText(), text);
        for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) { // no room is left behind
            const QString line = block.text();
            for (const auto &range : block.layout()->formats()) {
                if (range.format.intProperty(QTextFormat::FontPixelSize) != 1)
                    continue;
                QFont font = doc.defaultFont();
                font = range.format.font().resolve(font);
                QVERIFY(std::abs(QFontMetricsF(font).horizontalAdvance(line.sliced(range.start, range.length))) < 0.6 * range.length);
            }
        }
    }

    void webLinks_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("found"); // what shows, and where it leads
        const auto row = [](const char *name, const char *text, const QStringList &found) {
            QTest::newRow(name) << QString::fromUtf8(text) << found;
        };
        row("bare", "see https://a.b/c_d_e.", {"https://a.b/c_d_e", "https://a.b/c_d_e"});
        row("www", "www.a.org, yes", {"www.a.org", "https://www.a.org"});
        row("named", "[me](https://a.b) x", {"me", "https://a.b"});
        row("named www", "[me](www.a.b)", {"me", "https://www.a.b"});
        row("mail", "[me](mailto:a@b.c)", {"me", "mailto:a@b.c"});
        row("brackets", "(https://a.b/x_(y)) z", {"https://a.b/x_(y)", "https://a.b/x_(y)"});
        row("bold", "**https://a.b**", {"https://a.b", "https://a.b"});
        row("two", "https://a.b [c](http://d.e)", {"https://a.b", "https://a.b", "c", "http://d.e"});
        row("in code", "`https://a.b`", {});
        row("files", "[x](file:///etc/passwd) [y](javascript:alert) file:///etc/x", {});
        row("elsewhere", "[x](notes.md) a: b", {});
        row("nothing after", "https:// www. http://", {});
    }
    void webLinks()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, found);
        QStringList got;
        for (const WebSpan &span : webLinksInLine(text))
            got << text.sliced(span.from, span.to - span.from) << QString::fromLatin1(span.url.toEncoded());
        QCOMPARE(got, found);
    }

    void highlighting_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("part");
        QTest::addColumn<QString>("style");
        const auto row = [](const char *name, const char *text, const char *part, const char *style) {
            QTest::newRow(name) << QString::fromUtf8(text) << QString::fromUtf8(part) << QString::fromUtf8(style);
        };
        row("heading", "# Title", "Title", "size32 bold");
        row("heading marker", "# Title", "# ", "faint size32");
        row("bold", "a **b c** d", "b c", "bold");
        row("bold marker", "a **b c** d", "**", "faint");
        row("italic", "a *b c* d", "b c", "italic");
        row("bold italic", "**bold *both***", "both", "bold italic");
        row("strike", "~~old~~", "old", "strike");
        row("code", "`**x**`", "**x**", "accent mono");
        row("link", "[text](http://a.b)", "text", "accent underline");
        row("quote", "> said", "said", "italic");
        row("bullet", "- tea", "- ", "accent");
        row("done", "- [x] tea", "tea", "faint strike");
        row("box", "- [ ] tea", "[ ]", "hidden");
        row("ticked box", "1. [x] tea", "[x]", "hidden");
        row("box in code", "```\n- [ ] tea", "[ ]", "mono");
        row("no box", "- [x](http://a.b)", "x", "accent underline");
        row("rule", "- - -", "- - -", "faint");
        row("snake case", "a snake_case_word", "snake_case_word", "plain");
        row("arithmetic", "2 * 3 * 4", "2 * 3 * 4", "plain");
        row("nepali bold", "**राम्रो** दिन", "राम्रो", "bold");
        row("in fence", "```\n# not\n```", "# not", "mono");
        row("after fence", "```\nx\n```\nplain", "plain", "plain");
        row("one-line fence", "```x```\nplain", "plain", "plain");
    }

    void highlighting()
    {
        QFETCH(QString, text);
        QFETCH(QString, part);
        QFETCH(QString, style);
        QTextDocument doc(text);
        MarkdownHighlighter highlighter;
        highlighter.setDocument(&doc);
        highlighter.setColors(Qt::blue, Qt::green);
        highlighter.rehighlight();
        QCOMPARE(doc.toPlainText(), text);

        const auto at = int(text.indexOf(part));
        QVERIFY(at >= 0);
        const QTextBlock block = doc.findBlock(at);
        for (int i = at; i < at + part.size(); ++i) {
            QTextCharFormat f;
            for (const auto &range : block.layout()->formats()) {
                const int column = i - block.position();
                if (column >= range.start && column < range.start + range.length)
                    f = range.format;
            }
            QStringList found;
            if (f.hasProperty(QTextFormat::ForegroundBrush) && f.foreground().color() == QColor(Qt::blue))
                found << QStringLiteral("faint");
            if (f.hasProperty(QTextFormat::ForegroundBrush) && f.foreground().color() == QColor(Qt::green))
                found << QStringLiteral("accent");
            if (f.hasProperty(QTextFormat::ForegroundBrush) && f.foreground().color().alpha() == 0)
                found << QStringLiteral("hidden");
            if (f.intProperty(QTextFormat::FontPixelSize) == 32)
                found << QStringLiteral("size32");
            if (f.fontWeight() == QFont::Bold)
                found << QStringLiteral("bold");
            if (f.fontItalic())
                found << QStringLiteral("italic");
            if (f.fontStrikeOut())
                found << QStringLiteral("strike");
            if (f.fontUnderline())
                found << QStringLiteral("underline");
            if (f.hasProperty(QTextFormat::FontFamilies))
                found << QStringLiteral("mono");
            for (const QString &wanted : style.split(u' ')) {
                if (wanted == u"plain")
                    QCOMPARE(found, QStringList());
                else
                    QVERIFY2(found.contains(wanted), qPrintable(wanted + u" missing, has: " + found.join(u' ')));
            }
        }
    }

    void taskBoxes()
    {
        const auto start = [](const char *line) {
            const auto box = taskInLine(QString::fromUtf8(line));
            return box ? box->start + (box->ticked ? 100 : 0) : -1;
        };
        QCOMPARE(start("- [ ] a"), 2);
        QCOMPARE(start("  12) [x]"), 106);
        QCOMPARE(start("> - [X] a"), 104);
        QCOMPARE(start("- [ ]a"), -1);
        QCOMPARE(start("- [[x]] a"), -1);
        QCOMPARE(start("- [x](u)"), -1);
        QCOMPARE(start("[ ] a"), -1);

        QTextDocument doc(QStringLiteral("- [ ] a"));
        QVERIFY(!toggleTask(&doc, 3)); // only from where the box begins
        QCOMPARE(doc.toPlainText(), "- [ ] a");
    }

    void links_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("found"); // "text@start"
        const auto row = [](const char *name, const char *text, const char *found) {
            QTest::newRow(name) << QString::fromUtf8(text) << QString::fromUtf8(found);
        };
        row("none", "a [b] c", "");
        row("two", "a [[B c]] [[D]]", "B c@4 D@12");
        row("spaces", "[[ B   c ]]", "B c@2");
        row("empty", "[[]] [[ ]]", "");
        row("half", "[[a [[b]]", "b@6");
        row("extra brackets", "[[[a]]]", "a@3");
        row("across lines", "[[a\nb]]", "");
        row("later line", "x\n- [[b]]", "b@6");
        row("code", "`[[a]]` [[b]] ``[[c]]``", "b@10");
        row("fenced", "```\n[[a]]\n```\n[[b]]", "b@16");
        row("signs", "[[a|b *c* _d_]]", "a|b *c* _d_@2");
        row("nepali", "[[बुधबार]]", "बुधबार@2");
    }
    void links()
    {
        QFETCH(QString, text);
        QStringList found;
        for (const LinkSpan &span : linksIn(text)) {
            QCOMPARE(text.sliced(span.outerStart(), 2), "[[");
            QCOMPARE(text.sliced(span.outerEnd() - 2, 2), "]]");
            found.append(QStringLiteral("%1@%2").arg(span.text).arg(span.start));
        }
        QTEST(found.join(u' '), "found");
    }
    void namesAsLinks_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("text");
        QTest::newRow("plain") << "Trip to Pokhara" << "Trip to Pokhara";
        QTest::newRow("a link") << "about [[X]]" << "about X";
        QTest::newRow("brackets") << "a[1] ]b" << "a(1) )b";
        QTest::newRow("many") << "[[[x]]]" << "(x)";
        QTest::newRow("signs") << "a | *b* `c`" << "a | *b* 'c'";
        QTest::newRow("only brackets") << "[[]]" << "page";
        QTest::newRow("lines") << "a\n b" << "a b";
    }
    void namesAsLinks()
    {
        QFETCH(QString, name);
        const QString text = linkText(name);
        QTEST(text, "text");
        const auto spans = linksIn("x [[" + text + "]] y"); // it is read back as it was written
        QCOMPARE(spans.size(), 1);
        QCOMPARE(spans[0].text, text);
    }
    void highlightedLinks()
    {
        QTextDocument doc(QStringLiteral("**a** [[Is *not* it]] [[gone]] *b*"));
        MarkdownHighlighter highlighter;
        const auto look = [&](int column) {
            QTextCharFormat f;
            for (const auto &range : doc.begin().layout()->formats()) {
                if (column >= range.start && column < range.start + range.length)
                    f = range.format;
            }
            return f;
        };
        highlighter.setDocument(&doc);
        highlighter.setColors(Qt::blue, Qt::green);
        highlighter.rehighlight();
        QVERIFY(!look(9).hasProperty(QTextFormat::ForegroundBrush)); // the journal has no links
        QStringList there{QStringLiteral("Is *not* it")};
        highlighter.setLinks([&](const QString &text) { return there.contains(text); });
        highlighter.rehighlightLinks();
        QCOMPARE(look(6).foreground().color(), QColor(Qt::blue));
        QCOMPARE(look(8).foreground().color(), QColor(Qt::green));
        QVERIFY(look(8).fontUnderline());
        QVERIFY(!look(12).fontItalic()); // signs in a name are only part of the name
        QCOMPARE(look(12).foreground().color(), QColor(Qt::green));
        QCOMPARE(look(20).foreground().color(), QColor(Qt::blue));
        QVERIFY(look(24).foreground().color().alphaF() < 0.9);
        QVERIFY(!look(24).fontUnderline());
        QVERIFY(look(2).fontWeight() == QFont::Bold);
        QVERIFY(look(32).fontItalic());
        there.append(QStringLiteral("gone"));
        highlighter.rehighlightLinks();
        QVERIFY(look(24).fontUnderline());
    }

    void highlighterWithoutDocument()
    {
        MarkdownHighlighter highlighter;
        highlighter.setColors(Qt::blue, Qt::green);
        QVERIFY(!highlighter.document());
    }
};

QTEST_MAIN(TestEditing)
#include "test_editing.moc"
