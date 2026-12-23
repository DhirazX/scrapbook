#include "journal/linktext.h"

#include "journal/listediting.h"

#include <QRegularExpression>

namespace scrapbook {

QList<LinkSpan> linksInLine(const QString &line)
{
    static const QRegularExpression code(QStringLiteral(R"((`+)(.+?)\1)")); // as in the highlighter
    static const QRegularExpression link(QStringLiteral(R"(\[\[([^\[\]\n]+)\]\])"));
    QList<LinkSpan> found;
    if (!line.contains(QLatin1String("[[")))
        return found;
    QString text = line;
    if (text.contains(u'`')) {
        for (auto it = code.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            text.replace(m.capturedStart(), m.capturedLength(), QString(m.capturedLength(), u'\u00b7'));
        }
    }
    for (auto it = link.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        if (const QString name = m.captured(1).simplified(); !name.isEmpty())
            found.append({m.capturedStart(1), m.capturedLength(1), name});
    }
    return found;
}

QList<LinkSpan> linksIn(const QString &text)
{
    QList<LinkSpan> found;
    if (!text.contains(QLatin1String("[[")))
        return found; // most pages
    const bool anyCode = text.contains(QLatin1String("```"));
    FenceTracker fence;
    for (qsizetype start = 0; start <= text.size();) {
        qsizetype end = text.indexOf(u'\n', start);
        if (end < 0)
            end = text.size();
        const QStringView line = QStringView(text).sliced(start, end - start);
        if (!(anyCode && fence.feed(line.toString())) && line.contains(QLatin1String("[["))) {
            for (LinkSpan &span : linksInLine(line.toString())) {
                span.start += start;
                found.append(std::move(span));
            }
        }
        start = end + 1;
    }
    return found;
}

QString linkText(const QString &pageName)
{
    QString text = pageName;
    text.remove(QLatin1String("[[")).remove(QLatin1String("]]"));
    text.replace(u'[', u'(').replace(u']', u')').replace(u'`', u'\'');
    text = text.simplified();
    return text.isEmpty() ? QStringLiteral("page") : text;
}

}
