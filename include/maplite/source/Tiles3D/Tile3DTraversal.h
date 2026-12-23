#pragma once

#include "maplite/core/Ecef.h"
#include "maplite/core/Mat4d.h"
#include "maplite/source/Tiles3D/Tileset.h"

#include <QMatrix4x4>
#include <QSharedPointer>
#include <QVector>
#include <functional>

namespace maplite {
namespace source {

enum class Tile3DPlacementMode { LocalEnu, Globe };

struct Tile3DPlacement {
    Tile3DPlacementMode mode = Tile3DPlacementMode::LocalEnu;

    // LocalEnu
    double anchorLonDeg = 0.0;
    double anchorLatDeg = 0.0;
    double anchorHeightM = 0.0;       // terrain/anchor elevation (meters)
    double sceneScale = 1.0;          // 1 / cos(lat0)
    Vec3d anchorEcef;
    Vec3d east, north, up;
    double anchorMercX = 0.0;
    double anchorMercY = 0.0;

    // Globe
    double globeScale = 1.0 / proj::kWgs84A;

    /** ECEF (meters) -> placement scene coordinates (relative anchor for LocalEnu). */
    Mat4d ecefToScene() const;

    static Tile3DPlacement localEnu(double lonDeg, double latDeg, double anchorHeightM = 0.0);
    static Tile3DPlacement globe();

    uint64_t key() const;
};

struct Tile3DViewState {
    Vec3d eyeScene;
    QMatrix4x4 sceneToClip;           // placement scene coordinates -> clip space
    double viewportHeightPx = 1.0;
    double fovYDeg = 45.0;
    bool orthographic = false;
    double orthoResolutionMetersPerPx = 0.0;
    double maxScreenSpaceError = 16.0;
    int maxVisibleTiles = 512;
    int maxDepth = 32;
    double sceneToMeters = 1.0;       // multiply scene distance to get meters
};

struct Tile3DRenderItem {
    QSharedPointer<Tile3DNode> node;
    bool placeholder = false;
    double distanceMeters = 0.0;
    double sse = 0.0;
};

struct Tile3DRequest {
    QSharedPointer<Tile3DNode> node;
    double priority = 0.0;
};

struct Tile3DTraversalResult {
    QVector<Tile3DRenderItem> items;
    QVector<Tile3DRequest> requests;
    int visited = 0;
    int culled = 0;
};

using Tile3DContentReadyFn = std::function<bool(const QString& tileId)>;

Tile3DTraversalResult traverseTile3DTree(const QSharedPointer<const Tileset>& tileset,
                                         const Tile3DPlacement& placement,
                                         const Tile3DViewState& view,
                                         const Tile3DContentReadyFn& contentReady,
                                         bool usePlaceholders = true);

void invalidateTile3DSceneBounds(const QSharedPointer<Tile3DNode>& node);

/** Distance from point to AABB. */
double pointToAabbDistance(const Vec3d& p, const Vec3d& mn, const Vec3d& mx);

} // namespace source
} // namespace maplite
