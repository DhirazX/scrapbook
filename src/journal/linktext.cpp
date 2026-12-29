#include "journal/linktext.h"

#include "journal/listediting.h"

#include <QRegularExpression>

#include <algorithm>

namespace scrapbook {

namespace {

QString withoutCode(const QString &line)
{
    static const QRegularExpression code(QStringLiteral(R"((`+)(.+?)\1)")); // as in the highlighter
    QString text = line;
    if (text.contains(u'`')) {
        for (auto it = code.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            text.replace(m.capturedStart(), m.capturedLength(), QString(m.capturedLength(), u'\u00b7'));
        }
    }
    return text;
}

// Nothing else is opened from a text: files and programs could be anything.
QUrl webAddress(const QString &written)
{
    const bool complete = written.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
        || written.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)
        || written.startsWith(QLatin1String("mailto:"), Qt::CaseInsensitive);
    if (!complete && !written.startsWith(QLatin1String("www."), Qt::CaseInsensitive))
        return {};
    const QUrl url(complete ? written : QStringLiteral("https://") + written);
    return url.isValid() && (!url.host().isEmpty() || url.scheme() == u"mailto") ? url : QUrl();
}

}

QList<WebSpan> webLinksInLine(const QString &line)
{
    QList<WebSpan> found;
    if (!line.contains(u':') && !line.contains(QLatin1String("www."), Qt::CaseInsensitive))
        return found; // most lines
    static const QRegularExpression named(QStringLiteral(R"((\[)([^\]]+)(\]\(([^)\s]+)\)))")); // as in the highlighter
    static const QRegularExpression bare(QStringLiteral(R"((?<![\w/.@])(?:https?://|www\.)[^\s<>"`\x{b7}]+)"),
                                         QRegularExpression::CaseInsensitiveOption);
    QString text = withoutCode(line);
    for (auto it = named.globalMatch(QString(text)); it.hasNext();) {
        const auto m = it.next();
        if (const QUrl url = webAddress(m.captured(4)); !url.isEmpty())
            found.append({m.capturedStart(), m.capturedEnd(), m.capturedStart(2), m.capturedEnd(2), url});
        text.replace(m.capturedStart(), m.capturedLength(), QString(m.capturedLength(), u'\u00b7'));
    }
    for (auto it = bare.globalMatch(text); it.hasNext();) {
        const auto m = it.next();
        QString address = m.captured();
        // What ends the sentence, or closes what the address stands in, is not part of it.
        while (!address.isEmpty()) {
            const QChar last = address.back();
            if (QStringView(u".,;:!?'*_~]").contains(last) || (last == u')' && address.count(u')') > address.count(u'(')))
                address.chop(1);
            else
                break;
        }
        if (const QUrl url = webAddress(address); !url.isEmpty())
            found.append({m.capturedStart(), m.capturedStart() + address.size(), m.capturedStart(), m.capturedStart() + address.size(), url});
    }
    std::ranges::sort(found, {}, &WebSpan::start);
    return found;
}

QList<LinkSpan> linksInLine(const QString &line)
{
    QList<LinkSpan> found;
    if (!line.contains(QLatin1String("[[")))
        return found;
    const QString text = withoutCode(line);
    // By hand rather than by pattern: the list of pages does this for each of them at startup.
    qsizetype at = 0;
    while ((at = text.indexOf(QLatin1String("[["), at)) >= 0) {
        const qsizetype start = at + 2;
        qsizetype end = start;
        while (end < text.size() && text[end] != u'[' && text[end] != u']')
            ++end;
        if (end == start || !QStringView(text).sliced(end).startsWith(QLatin1String("]]"))) {
            at += end == start ? 1 : end - at;
            continue;
        }
        if (const QString name = text.sliced(start, end - start).simplified(); !name.isEmpty())
            found.append({start, end - start, name});
        at = end + 2;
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
