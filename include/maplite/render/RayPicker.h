#pragma once

#include "maplite/source/ModelAsset.h"

#include <QMatrix4x4>
#include <QVector3D>
#include <optional>

namespace maplite {
namespace render {

struct Ray {
    QVector3D origin;
    QVector3D direction; // normalized
};

struct RayHit {
    float t = 0.f;
    QString instanceId;
};

class RayPicker {
public:
    /** Ray-AABB slab test in the same space as bounds. */
    static bool intersectAABB(const Ray& ray, const source::AABB& box, float& tNear, float& tFar);

    /**
     * Transform world ray into model local space via inverse model matrix,
     * then test against local AABB.
     */
    static std::optional<float> intersectModel(const Ray& worldRay,
                                               const QMatrix4x4& modelMatrix,
                                               const source::AABB& localBounds);
};

} // namespace render
} // namespace maplite
