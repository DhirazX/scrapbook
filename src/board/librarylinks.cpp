// The part of BoardLibrary that deals with [[links]] between pages.
#include "board/boardlibrary.h"

#include "board/pagetitle.h"
#include "journal/linktext.h"

#include <algorithm>

namespace scrapbook {
namespace {

constexpr int kMostTargets = 40;

}

void BoardLibrary::setUpLinks()
{
    m_notes.setLinks([this](const QString &text) { return !resolve(text).isEmpty(); });
    // Typing out the whole name is as good as picking it.
    connect(&m_notes, &MarkdownEditor::linkClosed, this, [this](const QString &text) {
        const QString id = resolve(text);
        if (!m_links.contains(text) && names().isExact(text, id))
            m_links.insert(text, id);
    });
}

const PageNames &BoardLibrary::names() const
{
    if (!m_names)
        m_names.emplace(m_list);
    return *m_names;
}

QString BoardLibrary::resolve(const QString &text) const
{
    // A page that was picked and is gone is missing, even if another has its name.
    if (const auto it = m_links.constFind(text); it != m_links.cend())
        return names().has(*it) ? *it : QString();
    return names().find(text, m_board.id);
}

void BoardLibrary::listHasChanged(const QList<BoardStore::Info> &before)
{
    const auto same = [](const BoardStore::Info &a, const BoardStore::Info &b) {
        return a.id == b.id && a.name == b.name && a.readable == b.readable;
    };
    // Saving moves a page to the front, but this is about which pages there are.
    const auto byId = [](QList<BoardStore::Info> list) {
        std::ranges::sort(list, {}, &BoardStore::Info::id);
        return list;
    };
    if (!std::ranges::equal(before, m_list, same) && !std::ranges::equal(byId(before), byId(m_list), same)) {
        m_names.reset();
        m_notes.restyleLinks();
    }
    updateLinkedFrom();
}

QVariantList BoardLibrary::linkedFrom() const
{
    if (!m_linkedFrom)
        m_linkedFrom = findLinkedFrom();
    return *m_linkedFrom;
}

void BoardLibrary::updateLinkedFrom()
{
    if (!m_linkedFrom)
        return; // nobody is looking
    const QVariantList found = findLinkedFrom();
    if (found == *m_linkedFrom)
        return;
    m_linkedFrom = found;
    emit linkedFromChanged();
}

QVariantList BoardLibrary::findLinkedFrom() const
{
    QVariantList found;
    QStringList shown;
    for (const BoardStore::Info &page : std::as_const(m_list)) {
        if (page.id == m_board.id)
            continue;
        const bool links = std::ranges::any_of(page.links, [&](const auto &link) {
            return (link.second.isEmpty() ? names().find(link.first, page.id) : link.second) == m_board.id;
        });
        if (!links)
            continue;
        const QString name = !shown.contains(page.name) ? page.name // two of one name are told apart
            : names().labelFor(page.id, [&](const QString &text) { return !shown.contains(text); });
        shown.append(name);
        found.append(QVariantMap{{QStringLiteral("id"), page.id}, {QStringLiteral("name"), name}});
    }
    return found;
}

QVariantList BoardLibrary::linkTargets(const QString &query) const
{
    const QString wanted = linkText(query), typed = query.simplified();
    struct Match { int row; int order; };
    QList<Match> matches;
    bool exact = false;
    for (int i = 0; i < m_list.size(); ++i) {
        const BoardStore::Info &page = m_list[i];
        if (!page.readable || page.id == m_board.id)
            continue;
        const QString text = linkText(page.name);
        if (!typed.isEmpty() && !text.contains(wanted, Qt::CaseInsensitive))
            continue;
        const bool same = !typed.isEmpty() && text.compare(wanted, Qt::CaseInsensitive) == 0;
        exact |= same;
        const auto visited = m_visited.indexOf(page.id);
        matches.append({i, same ? -1 : visited >= 0 ? int(visited) : int(m_visited.size())});
    }
    std::ranges::stable_sort(matches, {}, &Match::order); // the list itself is by last change
    QVariantList found;
    const QDate yesterday = QDate::currentDate().addDays(-1);
    for (const Match &match : std::as_const(matches).first(std::min<qsizetype>(matches.size(), kMostTargets))) {
        const bool lately = m_list[match.row].modified.date() == yesterday; // a time alone would not say so
        found.append(QVariantMap{{QStringLiteral("id"), m_list[match.row].id}, {QStringLiteral("name"), m_list[match.row].name},
                                 {QStringLiteral("when"), lately ? tr("yesterday") : data(index(match.row), WhenRole)}});
    }
    if (const QString name = titleOf(QStringLiteral("# ") + typed); !exact && !name.isEmpty())
        found.append(QVariantMap{{QStringLiteral("id"), QString()}, {QStringLiteral("name"), name}, {QStringLiteral("when"), QString()}});
    return found;
}

QString BoardLibrary::textFor(const QString &id) const
{
    // The same text can lead to only one page, also for links that undo could bring back.
    const QList<LinkSpan> here = linksIn(m_notes.text());
    return names().labelFor(id, [&](const QString &text) {
        if (const auto it = m_links.constFind(text); it != m_links.cend())
            return *it == id;
        const bool written = std::ranges::any_of(here, [&](const LinkSpan &link) { return link.text == text; });
        return !written || resolve(text) == id;
    });
}

bool BoardLibrary::linkTo(const QString &id)
{
    const QString text = textFor(id);
    if (!m_notes.linking() || !editable() || text.isEmpty())
        return false;
    const int from = m_notes.linkStart() - 2;
    int to = m_notes.caret();
    if (QStringView(m_notes.text()).sliced(to).startsWith(QLatin1String("]]")))
        to += 2; // typed between brackets that were there
    m_links.insert(text, id); // first, so that the link is drawn as one that exists
    m_notes.endLinking();
    m_notes.replace(from, to, QStringLiteral("[[") + text + QStringLiteral("]]"));
    return true;
}

bool BoardLibrary::linkToNew(const QString &name)
{
    if (!m_notes.linking() || !editable())
        return false;
    const QString id = makePage(name);
    return !id.isEmpty() && linkTo(id);
}

bool BoardLibrary::insertLink(const QString &id, int position)
{
    const QString name = textFor(id);
    if (!editable() || name.isEmpty())
        return false;
    const QString text = m_notes.text();
    qsizetype at = std::clamp<qsizetype>(position, 0, text.size());
    QString before, after;
    const qsizetype titleEnd = text.indexOf(u'\n') < 0 ? text.size() : text.indexOf(u'\n');
    if (at <= titleEnd && !titleOf(text).isEmpty()) {
        // Not into the title, which would rename this page.
        at = std::min(titleEnd + 1, text.size());
        if (titleEnd == text.size())
            before = u'\n';
    }
    for (const LinkSpan &link : linksIn(text)) {
        if (at > link.outerStart() && at < link.outerEnd())
            at = link.outerEnd();
    }
    if (at > 0 && before.isEmpty() && !text[at - 1].isSpace() && text[at - 1] != u'(')
        before = u' ';
    if (at < text.size() && (text[at].isLetterOrNumber() || text[at] == u'['))
        after = u' ';
    m_links.insert(name, id);
    m_notes.endLinking();
    m_notes.replace(at, at, before + QStringLiteral("[[") + name + QStringLiteral("]]") + after);
    return true;
}

QString BoardLibrary::makePage(const QString &name)
{
    const QString title = titleOf(QStringLiteral("# ") + name.simplified());
    if (title.isEmpty())
        return {};
    const QString id = BoardStore::newId();
    const WriteResult result = m_store.save({id, title, {}, QStringLiteral("# ") + title + u'\n', {}}, {});
    setLinkProblem(result.status == WriteResult::Saved ? QString()
                       : tr("The page “%1” could not be made. %2").arg(title, result.error).trimmed());
    relist();
    return result.status == WriteResult::Saved ? id : QString();
}

bool BoardLibrary::followLink(const QString &text)
{
    if (!flush())
        return false;
    relist();
    if (const QString id = resolve(text); !id.isEmpty())
        return openBoard(id);
    if (!editable())
        return false;
    const QString id = makePage(text);
    if (id.isEmpty())
        return false;
    // The new page will get a better name one day, so tie the link to it now.
    m_links.insert(text, id);
    m_notes.restyleLinks();
    onEdited();
    return openBoard(id);
}

void BoardLibrary::setLinkProblem(const QString &problem)
{
    if (m_linkProblem == problem)
        return;
    m_linkProblem = problem;
    emit linkProblemChanged();
}

}
