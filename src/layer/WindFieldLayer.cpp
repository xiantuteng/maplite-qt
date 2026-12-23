#include "maplite/layer/WindFieldLayer.h"

#include <algorithm>
#include <cmath>

namespace maplite {
namespace layer {

void WindFieldLayer::setField(int width, int height, const QVector<float>& u,
                              const QVector<float>& v, const Extent& extent,
                              const QString& projection)
{
    if (width <= 0 || height <= 0 || u.size() != width * height || v.size() != width * height
        || !extent.isValid()) {
        width_ = 0;
        height_ = 0;
        u_.clear();
        v_.clear();
        emit changed();
        return;
    }
    width_ = width;
    height_ = height;
    u_ = u;
    v_ = v;
    extent_ = extent;
    projection_ = projection.trimmed().isEmpty() ? QStringLiteral("EPSG:3857") : projection.trimmed().toUpper();
    emit changed();
}

bool WindFieldLayer::sampleWind(const Coordinate& coord, double* outU, double* outV) const
{
    if (!hasField() || !coord.isFinite() || coord.x < extent_.minX || coord.x > extent_.maxX
        || coord.y < extent_.minY || coord.y > extent_.maxY) {
        return false;
    }
    const double fx = (coord.x - extent_.minX) / std::max(1e-12, extent_.width())
        * (width_ - 1);
    const double fy = (extent_.maxY - coord.y) / std::max(1e-12, extent_.height())
        * (height_ - 1);
    const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, width_ - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, height_ - 1);
    const int x1 = std::min(width_ - 1, x0 + 1);
    const int y1 = std::min(height_ - 1, y0 + 1);
    const double tx = fx - std::floor(fx);
    const double ty = fy - std::floor(fy);
    auto at = [&](const QVector<float>& a, int x, int y) {
        return static_cast<double>(a.at(y * width_ + x));
    };
    const double u = (at(u_, x0, y0) * (1 - tx) + at(u_, x1, y0) * tx) * (1 - ty)
        + (at(u_, x0, y1) * (1 - tx) + at(u_, x1, y1) * tx) * ty;
    const double v = (at(v_, x0, y0) * (1 - tx) + at(v_, x1, y0) * tx) * (1 - ty)
        + (at(v_, x0, y1) * (1 - tx) + at(v_, x1, y1) * tx) * ty;
    if (outU) *outU = u;
    if (outV) *outV = v;
    return true;
}

void WindFieldLayer::setDensity(int density)
{
    const int v = std::clamp(density, 2, 80);
    if (v == density_) return;
    density_ = v;
    emit changed();
}

void WindFieldLayer::setLineLengthPx(double px)
{
    lineLengthPx_ = std::clamp(px, 6.0, 300.0);
    emit changed();
}

void WindFieldLayer::setArrowSizePx(double px)
{
    arrowSizePx_ = std::clamp(px, 2.0, 40.0);
    emit changed();
}

void WindFieldLayer::setSpeedRange(double minSpeed, double maxSpeed)
{
    if (minSpeed > maxSpeed) std::swap(minSpeed, maxSpeed);
    minSpeed_ = minSpeed;
    maxSpeed_ = maxSpeed;
    emit changed();
}

} // namespace layer
} // namespace maplite
