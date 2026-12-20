#include "qtopenlayers/render/MapCamera.h"
#include "qtopenlayers/core/Projection.h"

#include <QtMath>
#include <cmath>

namespace ol {
namespace render {

void MapCamera::updateFromView(const View& view, double centerElevationLocal)
{
    origin_ = view.center();
    mode_ = view.mode();
    const double res = view.resolution();
    const double h = std::max(1, viewport_.height());
    const double w = std::max(1, viewport_.width());
    const double aspect = w / h;

    constexpr double fovY = 45.0 * proj::kPi / 180.0;
    distance_ = (h * res) / (2.0 * std::tan(fovY * 0.5));

    viewMatrix_.setToIdentity();
    projectionMatrix_.setToIdentity();

    if (view.pitch() < 1e-3) {
        const double halfW = 0.5 * w * res;
        const double halfH = 0.5 * h * res;
        projectionMatrix_.ortho(-halfW, halfW, -halfH, halfH, -1e7, 1e7);
        viewMatrix_.rotate(static_cast<float>(-view.rotation() * 180.0 / proj::kPi), 0, 0, 1);
    } else {
        const double near = std::max(1.0, distance_ * 0.005);
        const double far = std::max(50000.0, distance_ * 25.0);
        projectionMatrix_.perspective(45.0f, static_cast<float>(aspect), static_cast<float>(near),
                                      static_cast<float>(far));

        const double pitch = view.pitch() * proj::kPi / 180.0;
        const double bearing = view.rotation();
        const double cp = std::cos(pitch);
        const double sp = std::sin(pitch);
        const double cb = std::cos(bearing);
        const double sb = std::sin(bearing);

        // Orbit camera around local origin (0,0,centerElev).
        const QVector3D target(0.f, 0.f, static_cast<float>(centerElevationLocal));
        const QVector3D eye(static_cast<float>(distance_ * sp * sb),
                            static_cast<float>(-distance_ * sp * cb),
                            static_cast<float>(centerElevationLocal + distance_ * cp));
        viewMatrix_.lookAt(eye, target, QVector3D(0, 0, 1));
    }
}

Ray MapCamera::screenToRay(double sx, double sy) const
{
    const double w = std::max(1, viewport_.width());
    const double h = std::max(1, viewport_.height());
    const float ndcX = static_cast<float>((sx / w) * 2.0 - 1.0);
    const float ndcY = static_cast<float>(1.0 - (sy / h) * 2.0);

    bool ok = false;
    const QMatrix4x4 inv = viewProjection().inverted(&ok);
    Ray ray;
    if (!ok) {
        ray.origin = QVector3D(0, 0, 0);
        ray.direction = QVector3D(0, 0, -1);
        return ray;
    }
    const QVector3D nearP = inv.map(QVector3D(ndcX, ndcY, -1.f));
    const QVector3D farP = inv.map(QVector3D(ndcX, ndcY, 1.f));
    ray.origin = nearP;
    ray.direction = (farP - nearP).normalized();
    return ray;
}

Coordinate MapCamera::screenToGround(double sx, double sy, double groundZ) const
{
    const Ray ray = screenToRay(sx, sy);
    if (std::abs(ray.direction.z()) < 1e-8f) {
        return origin_;
    }
    const float t = static_cast<float>((groundZ - ray.origin.z()) / ray.direction.z());
    const QVector3D hit = ray.origin + ray.direction * t;
    return Coordinate(origin_.x + hit.x(), origin_.y + hit.y(), groundZ);
}

} // namespace render
} // namespace ol
