#include "board/boarddocument.h"

#include <QHash>

#include <algorithm>

namespace scrapbook {

namespace detail { // in element.cpp
bool usable(const Element &element);
Element rounded(Element element);
}

namespace {
constexpr qsizetype kStepsKept = 1000;
}

BoardDocument::BoardDocument(QObject *parent) : QObject(parent) {}

const Element *BoardDocument::find(const QString &id) const
{
    const auto it = std::ranges::find(m_elements, id, &Element::id);
    return it == m_elements.end() ? nullptr : &*it;
}

// A step is all additions, all removals or all alterations. An index is the place in
// the list that holds the element, and indexes rise within a step. So removing means
// dropping those places, and adding means filling them, in either direction.
void BoardDocument::apply(const Step &step, bool forward)
{
    QSet<QString> ids;
    ids.reserve(step.size());
    const auto oldSide = [&](const Edit &e) -> const std::optional<Element> & { return forward ? e.before : e.after; };
    const auto newSide = [&](const Edit &e) -> const std::optional<Element> & { return forward ? e.after : e.before; };
    for (const Edit &e : step)
        ids.insert((e.before ? e.before : e.after)->id);

    const Edit &first = step.first();
    if (oldSide(first) && newSide(first)) {
        for (const Edit &e : step)
            m_elements[e.index] = *newSide(e);
    } else {
        const bool adding = newSide(first).has_value();
        QList<Element> next;
        next.reserve(m_elements.size() + (adding ? step.size() : -step.size()));
        auto edit = step.cbegin();
        if (adding) {
            for (Element &element : m_elements) {
                for (; edit != step.cend() && edit->index == next.size(); ++edit)
                    next.append(*newSide(*edit));
                next.append(std::move(element));
            }
            for (; edit != step.cend(); ++edit)
                next.append(*newSide(*edit));
        } else {
            for (qsizetype i = 0; i < m_elements.size(); ++i) {
                if (edit != step.cend() && edit->index == i)
                    ++edit;
                else
                    next.append(std::move(m_elements[i]));
            }
        }
        m_elements = std::move(next);
    }
    emit changed(ids);
}

void BoardDocument::push(Step step)
{
    if (step.isEmpty())
        return;
    m_redo.clear();
    m_undo.append(step);
    if (m_undo.size() > kStepsKept)
        m_undo.removeFirst();
    apply(step, true); // last, because listeners may ask canUndo()
}

void BoardDocument::add(const QList<Element> &elements)
{
    QSet<QString> known;
    known.reserve(m_elements.size() + elements.size());
    for (const Element &e : std::as_const(m_elements))
        known.insert(e.id);
    Step step;
    for (const Element &given : elements) {
        if (!detail::usable(given))
            continue; // the file could not hold it
        Element e = detail::rounded(given);
        while (e.id.isEmpty() || known.contains(e.id))
            e.id = newElementId();
        known.insert(e.id);
        step.append({m_elements.size() + step.size(), std::nullopt, std::move(e)});
    }
    push(std::move(step));
}

void BoardDocument::remove(const QSet<QString> &ids)
{
    Step step;
    for (qsizetype i = 0; i < m_elements.size(); ++i) {
        if (ids.contains(m_elements.at(i).id))
            step.append({i, m_elements.at(i), std::nullopt});
    }
    push(std::move(step));
}

void BoardDocument::update(const QList<Element> &elements)
{
    QHash<QString, const Element *> wanted;
    wanted.reserve(elements.size());
    for (const Element &e : elements)
        wanted.insert(e.id, &e);
    Step step;
    for (qsizetype i = 0; i < m_elements.size(); ++i) {
        const Element &old = m_elements.at(i);
        const Element *given = wanted.value(old.id);
        if (!given || !detail::usable(*given))
            continue;
        Element next = detail::rounded(*given);
        if (next != old)
            step.append({i, old, std::move(next)});
    }
    push(std::move(step));
}

void BoardDocument::undo()
{
    if (m_undo.isEmpty())
        return;
    const Step step = m_undo.takeLast();
    m_redo.append(step);
    apply(step, false);
}

void BoardDocument::redo()
{
    if (m_redo.isEmpty())
        return;
    const Step step = m_redo.takeLast();
    m_undo.append(step);
    apply(step, true);
}

void BoardDocument::setDraft(const std::optional<Element> &draft)
{
    std::optional<Element> next;
    if (draft && detail::usable(*draft))
        next = detail::rounded(*draft);
    if (next == m_draft)
        return;
    m_draft = std::move(next);
    emit draftChanged();
}

QList<Element> BoardDocument::elementsWithDraft() const
{
    QList<Element> all = m_elements;
    if (m_draft) {
        const auto it = std::ranges::find(std::as_const(all), m_draft->id, &Element::id);
        if (it != all.cend())
            all[it - all.cbegin()] = *m_draft;
        else
            all.append(*m_draft);
    }
    return all;
}

BoardDocument::History BoardDocument::history() const
{
    return {m_elements, m_undo, m_redo};
}

void BoardDocument::restore(const History &history)
{
    if (history.elements != m_elements)
        return;
    m_undo = history.undo;
    m_redo = history.redo;
    emit changed({});
}

void BoardDocument::load(const QList<Element> &elements)
{
    m_draft.reset();
    m_undo.clear();
    m_redo.clear();
    m_elements.clear();
    m_elements.reserve(elements.size());
    QSet<QString> known;
    for (const Element &given : elements) {
        if (!detail::usable(given))
            continue;
        Element e = detail::rounded(given);
        while (e.id.isEmpty() || known.contains(e.id))
            e.id = newElementId();
        known.insert(e.id);
        m_elements.append(std::move(e));
    }
    emit loaded();
    emit changed({}); // the properties changed, even if no element was edited
}

}
