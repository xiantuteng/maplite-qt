#include "maplite/render/RayPicker.h"

#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace maplite {
namespace render {

bool RayPicker::intersectAABB(const Ray& ray, const source::AABB& box, float& tNear, float& tFar)
{
    if (!box.valid) {
        return false;
    }
    tNear = -std::numeric_limits<float>::infinity();
    tFar = std::numeric_limits<float>::infinity();

    const float origins[3] = {ray.origin.x(), ray.origin.y(), ray.origin.z()};
    const float dirs[3] = {ray.direction.x(), ray.direction.y(), ray.direction.z()};
    const float bmin[3] = {box.min.x(), box.min.y(), box.min.z()};
    const float bmax[3] = {box.max.x(), box.max.y(), box.max.z()};

    for (int i = 0; i < 3; ++i) {
        if (std::abs(dirs[i]) < 1e-8f) {
            if (origins[i] < bmin[i] || origins[i] > bmax[i]) {
                return false;
            }
            continue;
        }
        float t1 = (bmin[i] - origins[i]) / dirs[i];
        float t2 = (bmax[i] - origins[i]) / dirs[i];
        if (t1 > t2) {
            std::swap(t1, t2);
        }
        tNear = std::max(tNear, t1);
        tFar = std::min(tFar, t2);
        if (tNear > tFar) {
            return false;
        }
    }
    return tFar >= 0.f;
}

std::optional<float> RayPicker::intersectModel(const Ray& worldRay,
                                               const QMatrix4x4& modelMatrix,
                                               const source::AABB& localBounds)
{
    bool invertible = false;
    const QMatrix4x4 inv = modelMatrix.inverted(&invertible);
    if (!invertible) {
        return std::nullopt;
    }

    const QVector3D o = inv.map(worldRay.origin);
    const QVector3D p1 = inv.map(worldRay.origin + worldRay.direction);
    QVector3D d = p1 - o;
    if (d.lengthSquared() < 1e-12f) {
        return std::nullopt;
    }
    d.normalize();

    Ray local{o, d};
    float tNear = 0.f, tFar = 0.f;
    if (!intersectAABB(local, localBounds, tNear, tFar)) {
        return std::nullopt;
    }
    const float t = (tNear >= 0.f) ? tNear : tFar;
    if (t < 0.f) {
        return std::nullopt;
    }
    return t;
}

} // namespace render
} // namespace maplite
