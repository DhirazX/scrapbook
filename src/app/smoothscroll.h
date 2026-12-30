#pragma once
#include <QAbstractAnimation>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTimer>

namespace scrapbook {

// Scrolls a Flickable or ListView in place of Qt's own wheel handling, which moves little
// and stops dead on a touchpad. A wheel's notches run together into one soft movement. A
// touchpad moves the page along with the fingers, and it glides on when they let go. A Mac
// sends the glide too, so there the page only does as it is told.
class SmoothScroll : public QAbstractAnimation
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *flick READ flick WRITE setFlick NOTIFY flickChanged)
    Q_PROPERTY(QObject *bar MEMBER m_bar NOTIFY barChanged) // the scroll bar, shown meanwhile

public:
    explicit SmoothScroll(QObject *parent = nullptr);

    QQuickItem *flick() const { return m_flick; }
    void setFlick(QQuickItem *flick);
    int duration() const override { return -1; }

signals:
    void flickChanged();
    void barChanged();

protected:
    void updateCurrentTime(int now) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Moved { quint64 when; qreal by; };
    bool wheel(QWheelEvent *event);
    void goTo(qreal target, qreal pull);
    void place(qreal y);
    void halt();
    void showBar();
    qreal top() const;
    qreal bottom() const;
    bool movedByOthers() const;

    QPointer<QQuickItem> m_flick;
    QPointer<QObject> m_bar;
    QPointer<QQuickWindow> m_window; // watched for clicks while moving
    QTimer m_rest;
    QList<Moved> m_moved; // by the fingers, lately
    qreal m_y = 0;        // exact; what is shown is on whole pixels
    qreal m_shown = 0;
    qreal m_target = 0;
    qreal m_speed = 0; // pixels per second
    qreal m_pull = 0;  // how quickly the target is reached, per second
    int m_then = 0;
    bool m_touched = false; // fingers are on the touchpad
    const bool m_mac;       // the system glides and speeds up by itself
};

}
