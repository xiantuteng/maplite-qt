#include "maplite/render/MapCamera.h"
#include "maplite/core/Projection.h"

#include <QtMath>
#include <cmath>

namespace maplite {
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

    const QPointF cc = view.contentCenter(static_cast<int>(w), static_cast<int>(h));
    const double cx = cc.x();
    const double cy = cc.y();

    if (view.pitch() < 1e-3) {
        isOrtho_ = true;
        // 内边距：视图中心对齐内容区域中心（而非满视口中心）。
        projectionMatrix_.ortho(static_cast<float>(-cx * res), static_cast<float>((w - cx) * res),
                                static_cast<float>(-(h - cy) * res), static_cast<float>(cy * res),
                                -1e7f, 1e7f);
        viewMatrix_.rotate(static_cast<float>(-view.rotation() * 180.0 / proj::kPi), 0, 0, 1);
    } else {
        isOrtho_ = false;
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
        // 内边距：在投影空间中平移主点，使视图中心落到内容区域中心。
        const float ndcShiftX = static_cast<float>((cx - w * 0.5) / (w * 0.5));
        const float ndcShiftY = static_cast<float>(1.0 - (cy / h) * 2.0);
        for (int col = 0; col < 4; ++col) {
            projectionMatrix_(0, col) += ndcShiftX * projectionMatrix_(3, col);
            projectionMatrix_(1, col) += ndcShiftY * projectionMatrix_(3, col);
        }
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

Coordinate MapCamera::screenToGround(double sx, double sy, double groundZ, bool* ok) const
{
    if (ok) {
        *ok = false;
    }
    const Ray ray = screenToRay(sx, sy);
    const double dz = static_cast<double>(ray.direction.z());
    if (std::abs(dz) < 1e-8) {
        return origin_;
    }
    const double t = (groundZ - static_cast<double>(ray.origin.z())) / dz;
    if (isOrtho_) {
        if (!std::isfinite(t)) {
            return origin_;
        }
    } else {
        if (!(t > 0.0) || !std::isfinite(t)) {
            return origin_;
        }
        const double maxT = std::max(100.0, distance_ * 25.0);
        if (t > maxT) {
            return origin_;
        }
    }
    const double hitX = static_cast<double>(ray.origin.x()) + static_cast<double>(ray.direction.x()) * t;
    const double hitY = static_cast<double>(ray.origin.y()) + static_cast<double>(ray.direction.y()) * t;
    if (ok) {
        *ok = true;
    }
    return Coordinate(origin_.x + hitX, origin_.y + hitY, groundZ);
}

} // namespace render
} // namespace maplite
