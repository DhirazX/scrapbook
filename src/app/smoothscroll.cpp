#include "app/smoothscroll.h"

#include "common/config.h"

#include <QQuickWindow>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace scrapbook {

namespace {
constexpr qreal notch = 130;       // pixels for one step of a wheel
constexpr qreal fingers = 1.5;     // the page moves this much further than the fingers
constexpr qreal wheelPull = 20;    // there in about a quarter of a second
constexpr qreal glidePull = 2.5;   // runs out in a second or two
constexpr qreal slowest = 60;      // pixels per second; let go slower than this, it stays put
constexpr qreal fastest = 7000;
constexpr quint64 lately = 100;    // milliseconds that count for the speed of the fingers
}

SmoothScroll::SmoothScroll(QObject *parent) : QAbstractAnimation(parent), m_mac(likeMac())
{
    m_rest.setSingleShot(true);
    m_rest.setInterval(500);
    connect(&m_rest, &QTimer::timeout, this, [this] {
        if (m_bar && !m_bar->property("hovered").toBool() && !m_bar->property("pressed").toBool())
            m_bar->setProperty("active", false);
    });
}

void SmoothScroll::setFlick(QQuickItem *flick)
{
    if (flick == m_flick)
        return;
    halt();
    if (m_flick)
        m_flick->removeEventFilter(this);
    m_flick = flick;
    if (m_flick)
        m_flick->installEventFilter(this);
    emit flickChanged();
}

qreal SmoothScroll::top() const { return m_flick->property("originY").toReal() - m_flick->property("topMargin").toReal(); }

qreal SmoothScroll::bottom() const
{
    return std::max(top(), m_flick->property("originY").toReal() + m_flick->property("contentHeight").toReal()
                               + m_flick->property("bottomMargin").toReal() - m_flick->height());
}

// Typing, the scroll bar or a jump to somewhere else.
bool SmoothScroll::movedByOthers() const { return std::abs(m_flick->property("contentY").toReal() - m_shown) > 0.01; }

bool SmoothScroll::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_flick && event->type() == QEvent::Wheel)
        return wheel(static_cast<QWheelEvent *>(event));
    if (watched == m_window && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TouchBegin))
        halt(); // what is clicked must not move away
    return false;
}

bool SmoothScroll::wheel(QWheelEvent *event)
{
    const bool touchpad = event->phase() != Qt::NoScrollPhase;
    const bool ended = event->phase() == Qt::ScrollEnd;
    if (!m_flick->property("interactive").toBool() || bottom() - top() < 1)
        return false;
    if (event->angleDelta().y() == 0 && event->pixelDelta().y() == 0 && !ended && event->phase() != Qt::ScrollBegin)
        return false; // sideways
    event->accept();
    if (state() != Running || movedByOthers()) {
        halt();
        m_y = m_shown = m_flick->property("contentY").toReal();
    }

    if (!touchpad) {
        const qreal from = state() == Running && m_pull == wheelPull ? m_target : m_y;
        const qreal step = std::min(notch, m_flick->height() / 2);
        const bool exact = m_mac && event->pixelDelta().y() != 0; // some mice there say how far
        goTo(from - (exact ? event->pixelDelta().y() : event->angleDelta().y() / 120.0 * step), wheelPull);
        return true;
    }

    // Qt sends the end twice when neither direction moved; the second must not stop the glide.
    if (ended && !m_touched)
        return true;
    m_touched = !ended;
    halt();
    if (event->phase() == Qt::ScrollBegin)
        m_moved.clear();
    const quint64 now = event->timestamp();
    m_moved.removeIf([now](const Moved &moved) { return moved.when + lately < now || moved.when > now; });
    const qreal by = (m_mac ? 1 : fingers) * (event->pixelDelta().isNull() ? event->angleDelta().y() / 4.0 : event->pixelDelta().y());
    if (by != 0) {
        m_moved.append({now, -by});
        m_y = std::clamp(m_y - by, top(), bottom());
        place(m_y);
        showBar();
    }
    if (m_mac || event->phase() == Qt::ScrollMomentum)
        m_moved.clear(); // gliding on is not up to us
    if (ended) {
        qreal sum = 0; // the first one only says when it began
        for (qsizetype i = 1; i < m_moved.size(); ++i)
            sum += m_moved[i].by;
        const qreal speed = m_moved.size() < 2 ? 0
            : std::clamp(sum * 1000 / qreal(std::max<quint64>(16, now - m_moved.first().when)), -fastest, fastest);
        m_moved.clear();
        if (std::abs(speed) > slowest) {
            m_speed = speed;
            goTo(m_y + speed / glidePull, glidePull);
        }
    }
    return true;
}

void SmoothScroll::goTo(qreal target, qreal pull)
{
    m_target = std::clamp(target, top(), bottom());
    m_pull = pull;
    showBar();
    if (state() == Running)
        return;
    m_then = 0;
    m_window = m_flick->window();
    if (m_window)
        m_window->installEventFilter(this);
    start();
}

void SmoothScroll::updateCurrentTime(int now)
{
    if (!m_flick || state() != Running)
        return;
    const qreal time = std::min(now - m_then, 50) / 1000.0; // after a hitch it goes on, not ahead
    m_then = now;
    if (time <= 0)
        return;
    if (movedByOthers()) {
        halt();
        return;
    }
    // A critically damped spring: it keeps its speed when the target changes, and comes to
    // rest without swinging. With the target of a glide it just slows down evenly.
    m_target = std::clamp(m_target, top(), bottom());
    const qreal away = m_y - m_target;
    const qreal push = m_speed + m_pull * away;
    const qreal fade = std::exp(-m_pull * time);
    m_y = m_target + (away + push * time) * fade;
    m_speed = (m_speed - m_pull * push * time) * fade;
    const bool past = m_y < top() || m_y > bottom();
    const bool arrived = std::abs(m_y - m_target) < 0.5 && std::abs(m_speed) < 20;
    // A glide rests where it is once it is this slow, or its end would be a crawl.
    const bool there = arrived || (m_pull == glidePull && std::abs(m_speed) < 15);
    m_y = arrived ? m_target : std::clamp(m_y, top(), bottom());
    place(m_y);
    showBar();
    if (past || there)
        halt();
}

void SmoothScroll::place(qreal y)
{
    // On whole pixels of the screen, or the letters would shimmer.
    const qreal ratio = m_flick->window() ? m_flick->window()->effectiveDevicePixelRatio() : 1;
    m_flick->setProperty("contentY", std::clamp(std::round(y * ratio) / ratio, top(), bottom()));
    m_shown = m_flick->property("contentY").toReal();
}

void SmoothScroll::halt()
{
    m_speed = 0;
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = nullptr;
    stop();
}

void SmoothScroll::showBar()
{
    if (m_bar && !m_bar->property("active").toBool())
        m_bar->setProperty("active", true);
    m_rest.start();
}

}
