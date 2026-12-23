#pragma once
#include "board/element.h"

#include <QObject>
#include <QSet>

namespace scrapbook {

// The elements of one board, bottom to top, with undo. Every public change is
// exactly one undo step; a change that alters nothing adds no step.
class BoardDocument : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(bool empty READ isEmpty NOTIFY changed)

public:
    explicit BoardDocument(QObject *parent = nullptr);

    const QList<Element> &elements() const { return m_elements; }
    const Element *find(const QString &id) const; // valid until the next change
    bool isEmpty() const { return m_elements.isEmpty(); }

    void add(const QList<Element> &elements);         // on top
    void remove(const QSet<QString> &ids);
    void update(const QList<Element> &elements);      // matched by id; order is kept
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    // Text still being typed: saved with the board, but not yet an element or an undo
    // step. Replaces the element with the same id, or lies on top.
    void setDraft(const std::optional<Element> &draft);
    bool hasDraft() const { return m_draft.has_value(); }
    QList<Element> elementsWithDraft() const;

    // Replaces everything and forgets undo history.
    void load(const QList<Element> &elements);

    // Undo history, so a board that is closed and opened again can still go back.
    // Only taken back if the elements are exactly those it was made for.
    struct History;
    History history() const;
    void restore(const History &history);

signals:
    // `ids` were added, removed or altered. Compare with elements() to see which.
    void changed(const QSet<QString> &ids);
    void loaded();
    void draftChanged();

private:
    struct Edit { // one element before and after; either may be absent
        qsizetype index;
        std::optional<Element> before;
        std::optional<Element> after;
    };
    using Step = QList<Edit>;
public:
    struct History {
        QList<Element> elements;
        QList<Step> undo;
        QList<Step> redo;
    };

private:
    void apply(const Step &step, bool forward);
    void push(Step step);

    QList<Element> m_elements;
    std::optional<Element> m_draft;
    QList<Step> m_undo;
    QList<Step> m_redo;
};

}
