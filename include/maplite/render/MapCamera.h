#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/core/View.h"
#include "maplite/render/RayPicker.h"

#include <QMatrix4x4>
#include <QSize>

namespace maplite {
namespace render {

class MapCamera {
public:
    void setViewportSize(const QSize& size) { viewport_ = size; }
    QSize viewportSize() const { return viewport_; }

    void updateFromView(const View& view, double centerElevationLocal = 0.0);

    QMatrix4x4 viewMatrix() const { return viewMatrix_; }
    QMatrix4x4 projectionMatrix() const { return projectionMatrix_; }
    QMatrix4x4 viewProjection() const { return projectionMatrix_ * viewMatrix_; }

    Coordinate origin() const { return origin_; }
    double cameraDistance() const { return distance_; }

    Ray screenToRay(double sx, double sy) const;
    Coordinate screenToGround(double sx, double sy, double groundZ = 0.0, bool* ok = nullptr) const;

private:
    QSize viewport_{1, 1};
    Coordinate origin_;
    double distance_ = 1.0;
    bool isOrtho_ = true;
    QMatrix4x4 viewMatrix_;
    QMatrix4x4 projectionMatrix_;
    ViewMode mode_ = ViewMode::Mode2D;
};

} // namespace render
} // namespace maplite
