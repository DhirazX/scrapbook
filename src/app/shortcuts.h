#pragma once
#include "common/config.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QQmlEngine>
#include <QQuickWindow>

namespace scrapbook {

// What the interface has to know about the keys of this system.
class Shortcuts : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool mac READ mac CONSTANT)
public:
    bool mac() const { return likeMac(); }
    // "Ctrl+K" as it is called here: "Cmd+K" on a Mac.
    Q_INVOKABLE QString shown(const QString &keys) const { return shownKeys(keys); }
    // As if pressed: whatever has the keyboard deals with it. For the menu bar of a Mac.
    Q_INVOKABLE void press(QQuickWindow *window, const QString &keys) const
    {
        const QKeySequence sequence(keys, QKeySequence::PortableText);
        if (!window || sequence.isEmpty())
            return;
        for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
            QKeyEvent event(type, sequence[0].key(), sequence[0].keyboardModifiers());
            QCoreApplication::sendEvent(window, &event);
        }
    }
};

}
