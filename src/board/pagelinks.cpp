#include "board/pagelinks.h"

#include "board/pagetitle.h"
#include "journal/linktext.h"

#include <QLocale>

#include <algorithm>

namespace scrapbook {

PageLinks usedLinks(const PageLinks &links, const QString &notes)
{
    PageLinks used;
    if (links.isEmpty())
        return used;
    for (const LinkSpan &span : linksIn(notes)) {
        if (const auto it = links.constFind(span.text); it != links.cend())
            used.insert(it.key(), it.value());
    }
    return used;
}

PageNames::PageNames(const QList<BoardStore::Info> &pages)
{
    m_pages.reserve(pages.size());
    m_byName.reserve(pages.size());
    for (const BoardStore::Info &page : pages) {
        m_pages.insert(page.id, page);
        if (page.readable)
            m_byName[linkText(page.name).toCaseFolded()].append(page.id);
    }
}

QString PageNames::find(const QString &text, const QString &from) const
{
    const QStringList ids = m_byName.value(text.toCaseFolded());
    if (ids.size() < 2)
        return ids.value(0);
    const auto worth = [&](const QString &id) {
        return std::tuple(id != from, label(id) == text, m_pages[id].made());
    };
    return *std::ranges::max_element(ids, {}, worth);
}

QString PageNames::label(const QString &id) const
{
    const auto it = m_pages.constFind(id);
    return it == m_pages.cend() || !it->readable ? QString() : linkText(it->name);
}

QString PageNames::datedLabel(const QString &id) const
{
    const QDate day = QDate::fromString(m_pages[id].made().left(8), QStringLiteral("yyyyMMdd"));
    const bool thisYear = day.year() == QDate::currentDate().year();
    return QStringLiteral("%1 (%2)").arg(label(id), QLocale().toString(day, thisYear ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy")));
}

QString PageNames::labelFor(const QString &id, const std::function<bool(const QString &)> &free) const
{
    const QString plain = label(id);
    if (plain.isEmpty() || free(plain))
        return plain;
    const QString dated = datedLabel(id);
    QString text = dated;
    for (int i = 2; !free(text); ++i)
        text = dated + u' ' + QString::number(i);
    return text;
}

bool PageNames::isLabelOf(const QString &text, const QString &id) const
{
    if (text == label(id))
        return true;
    const QString dated = datedLabel(id);
    if (!text.startsWith(dated))
        return false;
    const QStringView rest = QStringView(text).sliced(dated.size());
    return rest.isEmpty() || (rest.size() > 1 && rest[0] == u' ' && std::ranges::all_of(rest.sliced(1), [](QChar c) { return c.isDigit(); }));
}

RefreshedLinks refreshedLinks(const QString &notes, const PageLinks &links, const PageNames &names, const QString &self)
{
    const QList<LinkSpan> spans = links.isEmpty() ? QList<LinkSpan>() : linksIn(notes);
    if (spans.isEmpty())
        return {notes, {}, {}};
    const qsizetype titleEnd = notes.indexOf(u'\n') < 0 ? notes.size() : notes.indexOf(u'\n');
    const qsizetype body = titleOf(notes).isEmpty() ? 0 : titleEnd;

    // First what stays as it is, so that no other link is given the same text.
    QHash<QString, QString> taken; // text to id
    QStringList stale;
    for (const LinkSpan &span : spans) {
        const QString id = links.value(span.text);
        if (id.isEmpty())
            taken.insert(span.text, names.find(span.text, self));
        else if (span.start < body || names.label(id).isEmpty() || names.isLabelOf(span.text, id))
            taken.insert(span.text, id);
        if (!id.isEmpty() && span.start >= body && !names.label(id).isEmpty() && !names.isLabelOf(span.text, id)
            && !stale.contains(span.text))
            stale.append(span.text);
    }
    QHash<QString, QString> renamed; // old text to new
    for (const QString &text : std::as_const(stale)) {
        const QString id = links.value(text);
        const QString next = names.labelFor(id, [&](const QString &wanted) {
            const auto it = taken.constFind(wanted);
            return it == taken.cend() || *it == id;
        });
        taken.insert(next, id);
        renamed.insert(text, next);
    }

    RefreshedLinks result;
    qsizetype done = 0;
    for (const LinkSpan &span : spans) {
        const QString id = links.value(span.text);
        const QString next = span.start < body ? QString() : renamed.value(span.text);
        if (!id.isEmpty())
            result.links.insert(next.isEmpty() ? span.text : next, id);
        if (next.isEmpty())
            continue;
        result.notes += QStringView(notes).sliced(done, span.start - done);
        result.notes += next;
        done = span.start + span.length;
        result.changes.append({span.start, span.length, next.size()});
    }
    result.notes += QStringView(notes).sliced(done);
    return result;
}

qsizetype RefreshedLinks::placeOf(qsizetype position) const
{
    qsizetype moved = 0;
    for (const Change &change : changes) {
        if (position <= change.start)
            break;
        if (position < change.start + change.was) // inside a name that is written differently now
            return change.start + moved + std::min(position - change.start, change.is);
        moved += change.is - change.was;
    }
    return position + moved;
}

}
