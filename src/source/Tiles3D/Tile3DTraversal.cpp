#include "maplite/source/Tiles3D/Tile3DTraversal.h"

#include "maplite/core/Projection.h"

#include <QSet>
#include <QVector4D>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace maplite {
namespace source {
namespace {

constexpr double kDeg2Rad = 3.14159265358979323846 / 180.0;

Mat4d placementEcefToScene(const Tile3DPlacement& p)
{
    if (p.mode == Tile3DPlacementMode::Globe) {
        return Mat4d::scale(p.globeScale, p.globeScale, p.globeScale);
    }
    const double s = p.sceneScale;
    Mat4d m;
    // R rows = east, north, up; multiply by scale and subtract anchor.
    m.m[0] = s * p.east.x;
    m.m[1] = s * p.north.x;
    m.m[2] = s * p.up.x;
    m.m[3] = 0.0;
    m.m[4] = s * p.east.y;
    m.m[5] = s * p.north.y;
    m.m[6] = s * p.up.y;
    m.m[7] = 0.0;
    m.m[8] = s * p.east.z;
    m.m[9] = s * p.north.z;
    m.m[10] = s * p.up.z;
    m.m[11] = 0.0;
    m.m[12] = -s * p.east.dot(p.anchorEcef);
    m.m[13] = -s * p.north.dot(p.anchorEcef);
    m.m[14] = -s * p.up.dot(p.anchorEcef);
    m.m[15] = 1.0;
    return m;
}

void computeSceneBounds(Tile3DNode& node, const Mat4d& ecefToScene)
{
    Vec3d emn, emx;
    if (!boundingVolumeToEcefAabb(node.boundingVolume, node.worldEcef, emn, emx)) {
        node.sceneBoundsValid = true;
        node.sceneBoundsMin = node.sceneCenter = {0, 0, 0};
        node.sceneBoundsMax = {0, 0, 0};
        node.sceneRadius = 0.0;
        return;
    }
    Vec3d mn{1e300, 1e300, 1e300};
    Vec3d mx{-1e300, -1e300, -1e300};
    for (int i = 0; i < 8; ++i) {
        const Vec3d corner{(i & 1) ? emx.x : emn.x,
                           (i & 2) ? emx.y : emn.y,
                           (i & 4) ? emx.z : emn.z};
        const Vec3d q = ecefToScene.transformPoint(corner);
        mn.x = std::min(mn.x, q.x);
        mn.y = std::min(mn.y, q.y);
        mn.z = std::min(mn.z, q.z);
        mx.x = std::max(mx.x, q.x);
        mx.y = std::max(mx.y, q.y);
        mx.z = std::max(mx.z, q.z);
    }
    node.sceneBoundsMin = mn;
    node.sceneBoundsMax = mx;
    node.sceneCenter = (mn + mx) * 0.5;
    node.sceneRadius = 0.5 * (mx - mn).length();
    node.sceneBoundsValid = true;
}

bool aabbIntersectsFrustum(const QMatrix4x4& m, const Vec3d& mn, const Vec3d& mx)
{
    const QVector4D clip[8] = {
        m * QVector4D(static_cast<float>(mn.x), static_cast<float>(mn.y), static_cast<float>(mn.z), 1.f),
        m * QVector4D(static_cast<float>(mx.x), static_cast<float>(mn.y), static_cast<float>(mn.z), 1.f),
        m * QVector4D(static_cast<float>(mn.x), static_cast<float>(mx.y), static_cast<float>(mn.z), 1.f),
        m * QVector4D(static_cast<float>(mx.x), static_cast<float>(mx.y), static_cast<float>(mn.z), 1.f),
        m * QVector4D(static_cast<float>(mn.x), static_cast<float>(mn.y), static_cast<float>(mx.z), 1.f),
        m * QVector4D(static_cast<float>(mx.x), static_cast<float>(mn.y), static_cast<float>(mx.z), 1.f),
        m * QVector4D(static_cast<float>(mn.x), static_cast<float>(mx.y), static_cast<float>(mx.z), 1.f),
        m * QVector4D(static_cast<float>(mx.x), static_cast<float>(mx.y), static_cast<float>(mx.z), 1.f),
    };
    bool allBehind = true;
    bool outRight = true, outLeft = true, outTop = true, outBottom = true;
    bool outFar = true, outNear = true;
    for (const QVector4D& c : clip) {
        if (c.w() >= 0.f) allBehind = false;
        if (!(c.x() > c.w())) outRight = false;
        if (!(c.x() < -c.w())) outLeft = false;
        if (!(c.y() > c.w())) outTop = false;
        if (!(c.y() < -c.w())) outBottom = false;
        if (!(c.z() > c.w())) outFar = false;
        if (!(c.z() < -c.w())) outNear = false;
    }
    if (allBehind) return false;
    if (outRight || outLeft || outTop || outBottom || outFar || outNear) return false;
    return true;
}

double computeSSE(const Tile3DNode& node, const Tile3DViewState& view, double distanceMeters)
{
    if (view.orthographic) {
        const double res = std::max(1e-9, view.orthoResolutionMetersPerPx);
        return node.geometricError / res;
    }
    const double fovRad = std::max(1e-6, view.fovYDeg * kDeg2Rad);
    const double d = std::max(1e-3, distanceMeters);
    return node.geometricError * view.viewportHeightPx
        / (2.0 * d * std::tan(fovRad * 0.5));
}

} // namespace

double pointToAabbDistance(const Vec3d& p, const Vec3d& mn, const Vec3d& mx)
{
    const double dx = std::max({mn.x - p.x, 0.0, p.x - mx.x});
    const double dy = std::max({mn.y - p.y, 0.0, p.y - mx.y});
    const double dz = std::max({mn.z - p.z, 0.0, p.z - mx.z});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

Mat4d Tile3DPlacement::ecefToScene() const
{
    return placementEcefToScene(*this);
}

Tile3DPlacement Tile3DPlacement::localEnu(double lonDeg, double latDeg, double anchorHeightM)
{
    Tile3DPlacement p;
    p.mode = Tile3DPlacementMode::LocalEnu;
    p.anchorLonDeg = lonDeg;
    p.anchorLatDeg = latDeg;
    p.anchorHeightM = anchorHeightM;
    p.sceneScale = 1.0 / std::max(0.2, std::cos(latDeg * kDeg2Rad));
    p.anchorEcef = proj::ecefFromGeodetic(lonDeg, latDeg, 0.0);
    proj::enuBasis(lonDeg, latDeg, p.east, p.north, p.up);
    const Coordinate merc = proj::fromLonLat(lonDeg, latDeg);
    p.anchorMercX = merc.x;
    p.anchorMercY = merc.y;
    return p;
}

Tile3DPlacement Tile3DPlacement::globe()
{
    Tile3DPlacement p;
    p.mode = Tile3DPlacementMode::Globe;
    p.globeScale = 1.0 / proj::kWgs84A;
    return p;
}

uint64_t Tile3DPlacement::key() const
{
    auto mix = [](uint64_t h, double v) {
        uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        h ^= bits + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
        return h;
    };
    uint64_t h = static_cast<uint64_t>(mode);
    h = mix(h, anchorLonDeg);
    h = mix(h, anchorLatDeg);
    h = mix(h, anchorHeightM);
    h = mix(h, sceneScale);
    h = mix(h, globeScale);
    return h;
}

void invalidateTile3DSceneBounds(const QSharedPointer<Tile3DNode>& node)
{
    if (!node) return;
    node->sceneBoundsValid = false;
    for (const auto& child : node->children) {
        invalidateTile3DSceneBounds(child);
    }
}

Tile3DTraversalResult traverseTile3DTree(const QSharedPointer<const Tileset>& tileset,
                                         const Tile3DPlacement& placement,
                                         const Tile3DViewState& view,
                                         const Tile3DContentReadyFn& contentReady,
                                         bool usePlaceholders)
{
    Tile3DTraversalResult result;
    if (!tileset || !tileset->root) {
        return result;
    }
    const Mat4d ecefToScene = placement.ecefToScene();
    QSet<QString> requested;
    QSet<QString> emitted;
    int totalVisible = 0;

    auto isReady = [&](const QSharedPointer<Tile3DNode>& node) -> bool {
        if (!node || node->contentIsExternalTileset) return false;
        if (!node->content) return false;
        return contentReady ? contentReady(node->id) : (node->state == Tile3DNode::LoadState::Ready);
    };

    auto addItem = [&](const QSharedPointer<Tile3DNode>& node, bool placeholder,
                       double distanceM, double sse) -> bool {
        if (!node || emitted.contains(node->id)) return false;
        if (result.items.size() >= std::max(1, view.maxVisibleTiles)) return false;
        emitted.insert(node->id);
        Tile3DRenderItem item;
        item.node = node;
        item.placeholder = placeholder;
        item.distanceMeters = distanceM;
        item.sse = sse;
        result.items.push_back(item);
        ++totalVisible;
        return true;
    };

    auto requestNode = [&](const QSharedPointer<Tile3DNode>& node, double priority) {
        if (!node || !node->content || node->contentIsExternalTileset) return;
        if (requested.contains(node->id)) return;
        if (isReady(node)) return;
        requested.insert(node->id);
        Tile3DRequest req;
        req.node = node;
        req.priority = priority;
        result.requests.push_back(req);
    };

    struct VisitResult {
        bool rendered = false;
        bool complete = false;
    };
    std::function<VisitResult(const QSharedPointer<Tile3DNode>&, int)> visit;
    visit = [&](const QSharedPointer<Tile3DNode>& node, int depth) -> VisitResult {
        // Culled / too-deep nodes need no ancestor placeholder.
        if (!node || depth > std::max(1, view.maxDepth)) {
            return {false, true};
        }
        ++result.visited;
        if (!node->sceneBoundsValid) {
            computeSceneBounds(*node, ecefToScene);
        }
        if (!aabbIntersectsFrustum(view.sceneToClip, node->sceneBoundsMin, node->sceneBoundsMax)) {
            ++result.culled;
            return {false, true};
        }

        const double distScene = pointToAabbDistance(view.eyeScene, node->sceneBoundsMin,
                                                     node->sceneBoundsMax);
        const double distMeters = distScene * view.sceneToMeters;
        const double sse = computeSSE(*node, view, distMeters);

        // External tileset: request expansion, no drawable content on this node itself.
        if (node->contentIsExternalTileset) {
            if (!node->externalTilesetLoaded) {
                if (!requested.contains(node->id)) {
                    requested.insert(node->id);
                    Tile3DRequest req;
                    req.node = node;
                    req.priority = sse;
                    result.requests.push_back(req);
                }
                return {false, false};
            }
        }

        const bool ready = isReady(node);
        const bool hasChildren = !node->children.isEmpty();
        const bool hasOwnContent = node->content && !node->contentIsExternalTileset;
        // Nodes without drawable content (root/expanded external tilesets) must
        // always descend so their children can be rendered.
        const bool needsRefine = hasChildren && (depth < view.maxDepth)
            && ((sse > view.maxScreenSpaceError && node->geometricError > 0.0)
                || !hasOwnContent);

        if (!needsRefine) {
            if (ready) {
                return {addItem(node, false, distMeters, sse), true};
            }
            requestNode(node, sse);
            return {false, false};
        }

        bool anyChildRendered = false;
        bool allChildrenComplete = true;
        for (const auto& child : node->children) {
            const VisitResult r = visit(child, depth + 1);
            anyChildRendered = anyChildRendered || r.rendered;
            allChildrenComplete = allChildrenComplete && r.complete;
        }

        if (node->refineAdd) {
            // ADD: keep the parent as an additive layer alongside children.
            const bool parentRendered = ready && hasOwnContent;
            if (parentRendered) {
                addItem(node, false, distMeters, sse);
            } else if (hasOwnContent) {
                requestNode(node, sse * 0.5);
            }
            const bool complete = allChildrenComplete && (ready || !hasOwnContent);
            return {parentRendered || anyChildRendered, complete};
        }

        // REPLACE: children fully cover the parent once all of them are complete.
        if (allChildrenComplete && anyChildRendered) {
            return {true, true};
        }
        if (!allChildrenComplete) {
            // Keep the parent as a depth-offset placeholder until every child is
            // complete, so partially loaded children never leave holes.
            if (ready) {
                const bool added = addItem(node, usePlaceholders, distMeters, sse);
                return {added || anyChildRendered, false};
            }
            requestNode(node, sse);
            return {anyChildRendered, false};
        }

        // No child rendered and all children complete (e.g. all culled): cover
        // with this node's own content if available.
        if (ready) {
            const bool added = addItem(node, false, distMeters, sse);
            return {added, true};
        }
        requestNode(node, sse);
        return {false, false};
    };

    visit(tileset->root, 0);

    // Sort render items: opaque ordering can be refined by renderer; keep nearest first.
    std::sort(result.items.begin(), result.items.end(),
              [](const Tile3DRenderItem& a, const Tile3DRenderItem& b) {
                  return a.distanceMeters < b.distanceMeters;
              });
    std::sort(result.requests.begin(), result.requests.end(),
              [](const Tile3DRequest& a, const Tile3DRequest& b) {
                  return a.priority > b.priority;
              });
    return result;
}

} // namespace source
} // namespace maplite
