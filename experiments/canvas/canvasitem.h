#pragma once
#include "shapes.h"

#include <QElapsedTimer>
#include <QQuickItem>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

struct SyncStats { int built = 0; int rebuilt = 0; double buildMs = 0; int visible = 0; qint64 vertices = 0; };

class CanvasItem : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int elementCount READ elementCount NOTIFY changed)
    Q_PROPERTY(int zoomPercent READ zoomPercent NOTIFY changed)
public:
    explicit CanvasItem(QQuickItem *parent = nullptr);

    int elementCount() const { return int(m_elements.size()); }
    int zoomPercent() const { return qRound(m_zoom * 100); }
    void load(int count);
    void setView(QPointF centre, double zoom);
    double fitZoom() const;
    QRectF world() const { return m_world; }
    SyncStats lastSync() const { return m_sync; } // written while the GUI thread is blocked

signals:
    void changed();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void keyReleaseEvent(QKeyEvent *e) override;
    bool event(QEvent *e) override;

private:
    QPointF toWorld(QPointF p) const { return (p - m_offset) / m_zoom; }
    void zoomAt(QPointF p, double factor);
    void zoomChanged();
    void finishStroke();

    std::vector<Element> m_elements;
    QRectF m_world;
    QPointF m_offset;
    double m_zoom = 1;
    double m_detail = 1; // zoom that geometry should be built for
    QTimer m_settle;
    Path m_live;
    bool m_drawing = false, m_panning = false, m_space = false;
    QPointF m_last;
    SyncStats m_sync;
    int m_generation = 0;
};
