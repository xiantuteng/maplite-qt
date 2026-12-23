#include "maplite/layer/GpuPointLayer.h"

namespace maplite {
namespace layer {

void GpuPointLayer::addPoint(const GpuPoint& point)
{
    points_.append(point);
    emit changed();
}

void GpuPointLayer::addPoints(const QVector<GpuPoint>& points)
{
    if (points.isEmpty()) return;
    points_ += points;
    emit changed();
}

void GpuPointLayer::setPoints(const QVector<GpuPoint>& points)
{
    points_ = points;
    emit changed();
}

void GpuPointLayer::clearPoints()
{
    if (points_.isEmpty()) return;
    points_.clear();
    emit changed();
}

void GpuPointLayer::setPointSize(float size)
{
    const float v = size > 0.0f ? size : 1.0f;
    if (v == pointSize_) return;
    pointSize_ = v;
    usePointSize_ = true;
    emit changed();
}

void GpuPointLayer::setColor(const QColor& color)
{
    color_ = color;
    emit changed();
}

} // namespace layer
} // namespace maplite
