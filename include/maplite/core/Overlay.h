#pragma once

#include "maplite/core/Coordinate.h"

#include <QObject>
#include <QPointF>
#include <QSizeF>
#include <QString>

namespace maplite {

enum class OverlayPositioning {
    BottomLeft = 0,
    BottomCenter,
    BottomRight,
    CenterLeft,
    CenterCenter,
    CenterRight,
    TopLeft,
    TopCenter,
    TopRight
};

/**
 * Map overlay anchored to a geographic/projected coordinate (OpenLayers Overlay).
 * `computeScreenPosition` returns the top-left pixel of the overlay widget.
 */
class Overlay : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString id READ id WRITE setId NOTIFY idChanged)
    Q_PROPERTY(bool visible READ visible WRITE setVisible NOTIFY visibleChanged)
public:
    explicit Overlay(QObject* parent = nullptr);

    QString id() const { return id_; }
    void setId(const QString& id);

    Coordinate position() const { return position_; }
    void setPosition(const Coordinate& position);

    QPointF offset() const { return offset_; }
    void setOffset(const QPointF& offset);
    void setOffset(double x, double y) { setOffset(QPointF(x, y)); }

    OverlayPositioning positioning() const { return positioning_; }
    void setPositioning(OverlayPositioning positioning);

    bool visible() const { return visible_; }
    void setVisible(bool visible);

    /**
     * Compute the overlay's top-left screen pixel given the projected anchor
     * pixel of `position()` and the overlay's pixel size.
     */
    QPointF computeScreenPosition(const QPointF& projectedPx, const QSizeF& overlaySize) const;

signals:
    void changed();
    void idChanged();
    void visibleChanged(bool visible);
    void positionChanged();

private:
    QString id_;
    Coordinate position_;
    QPointF offset_{0.0, 0.0};
    OverlayPositioning positioning_ = OverlayPositioning::TopLeft;
    bool visible_ = true;
};

} // namespace maplite
