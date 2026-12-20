#include "maplite/core/Overlay.h"

namespace maplite {

Overlay::Overlay(QObject* parent)
    : QObject(parent)
{
}

void Overlay::setId(const QString& id)
{
    if (id_ == id) {
        return;
    }
    id_ = id;
    emit idChanged();
    emit changed();
}

void Overlay::setPosition(const Coordinate& position)
{
    if (position_.approximatelyEqual(position, 1e-12)) {
        return;
    }
    position_ = position;
    emit positionChanged();
    emit changed();
}

void Overlay::setOffset(const QPointF& offset)
{
    if (offset_ == offset) {
        return;
    }
    offset_ = offset;
    emit changed();
}

void Overlay::setPositioning(OverlayPositioning positioning)
{
    if (positioning_ == positioning) {
        return;
    }
    positioning_ = positioning;
    emit changed();
}

void Overlay::setVisible(bool visible)
{
    if (visible_ == visible) {
        return;
    }
    visible_ = visible;
    emit visibleChanged(visible_);
    emit changed();
}

QPointF Overlay::computeScreenPosition(const QPointF& projectedPx, const QSizeF& overlaySize) const
{
    const double w = overlaySize.width();
    const double h = overlaySize.height();
    double ax = 0.0;
    double ay = 0.0;
    switch (positioning_) {
    case OverlayPositioning::BottomLeft:
        ax = 0.0;
        ay = h;
        break;
    case OverlayPositioning::BottomCenter:
        ax = w * 0.5;
        ay = h;
        break;
    case OverlayPositioning::BottomRight:
        ax = w;
        ay = h;
        break;
    case OverlayPositioning::CenterLeft:
        ax = 0.0;
        ay = h * 0.5;
        break;
    case OverlayPositioning::CenterCenter:
        ax = w * 0.5;
        ay = h * 0.5;
        break;
    case OverlayPositioning::CenterRight:
        ax = w;
        ay = h * 0.5;
        break;
    case OverlayPositioning::TopLeft:
        ax = 0.0;
        ay = 0.0;
        break;
    case OverlayPositioning::TopCenter:
        ax = w * 0.5;
        ay = 0.0;
        break;
    case OverlayPositioning::TopRight:
        ax = w;
        ay = 0.0;
        break;
    }
    return QPointF(projectedPx.x() + offset_.x() - ax, projectedPx.y() + offset_.y() - ay);
}

} // namespace maplite
