#pragma once

#include "maplite/core/Ecef.h"
#include "maplite/core/Extent.h"
#include "maplite/core/Mat4d.h"

#include <QByteArray>
#include <QHash>
#include <QSharedPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>
#include <memory>

namespace maplite {
namespace source {

struct BoundingVolume {
    enum class Kind { None, Box, Sphere, Region };
    Kind kind = Kind::None;
    double box[12] = {};    // center(3) + halfAxes(9), tile local
    double sphere[4] = {};  // center(3) + radius
    double region[6] = {};  // west,south,east,north (radians), minH,maxH (meters)

    bool isValid() const { return kind != Kind::None; }
};

struct TileContentRef {
    QString uri;            // original relative/absolute URI
    QString resolvedUrl;    // resolved absolute URL or local file URL
    QString tileId;         // owning tile id
};

struct Tile3DNode {
    QString id;
    int depth = 0;
    BoundingVolume boundingVolume;
    double geometricError = 0.0;
    bool refineAdd = false; // false=REPLACE, true=ADD
    Mat4d localTransform;
    Mat4d worldEcef;
    QVector<QSharedPointer<Tile3DNode>> children;
    QSharedPointer<TileContentRef> content;
    QVector<QSharedPointer<TileContentRef>> contents; // 3D Tiles 1.1 multiple contents
    bool contentIsExternalTileset = false;
    bool externalTilesetLoaded = false;
    /** glTF up-axis declared by the owning tileset ("Y" or "Z"). */
    QString gltfUpAxis = QStringLiteral("Y");

    enum class LoadState { Empty, Requested, Loading, Ready, Failed };
    LoadState state = LoadState::Empty;
    QString lastError;

    // Cached scene bounds (filled by placement/traversal; invalidated when placement changes)
    mutable bool sceneBoundsValid = false;
    mutable Vec3d sceneBoundsMin;
    mutable Vec3d sceneBoundsMax;
    mutable Vec3d sceneCenter;
    mutable double sceneRadius = 0.0;
};

struct Tileset {
    QString version;
    QString baseUrl;
    QString gltfUpAxis = QStringLiteral("Y");
    double geometricError = 0.0;
    QSharedPointer<Tile3DNode> root;
    QStringList extensionsUsed;
    QStringList extensionsRequired;
    int nodeCount = 0;
    Extent rootExtentWgs84;
    QHash<QString, QSharedPointer<Tile3DNode>> nodeIndex;

    bool hasUnsupportedRequiredExtension(QString* outName = nullptr) const;
};

/**
 * Parse tileset.json content. baseUrl must be the absolute URL of the tileset.json
 * (e.g. https://host/path/tileset.json or file:///path/tileset.json).
 */
QSharedPointer<Tileset> parseTilesetJson(const QByteArray& json,
                                         const QUrl& baseUrl,
                                         QString* error = nullptr);

/** Root bounding volume center in WGS84 degrees/meters (for default anchor). */
bool tilesetRootCenterWgs84(const Tileset& tileset, double& lonDeg, double& latDeg,
                            double& heightM);

/** Transform a bounding volume to ECEF AABB (for culling / distance). */
bool boundingVolumeToEcefAabb(const BoundingVolume& bv, const Mat4d& worldEcef,
                              Vec3d& outMin, Vec3d& outMax);

/** Find a node by id in the tileset tree. */
QSharedPointer<Tile3DNode> findTile3DNode(const QSharedPointer<Tile3DNode>& root,
                                          const QString& id);

} // namespace source
} // namespace maplite
