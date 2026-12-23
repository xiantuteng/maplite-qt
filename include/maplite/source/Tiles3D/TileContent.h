#pragma once

#include "maplite/core/Mat4d.h"
#include "maplite/source/ModelAsset.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVector>
#include <QVector3D>
#include <functional>
#include <vector>

namespace maplite {
namespace source {

enum class Tile3DAlphaMode { Opaque, Mask, Blend };

struct Tile3DVertex {
    float px = 0, py = 0, pz = 0;
    float nx = 0, ny = 0, nz = 1;
    float u = 0, v = 0;
    unsigned char r = 255, g = 255, b = 255, a = 255;
};

struct Tile3DMaterial {
    QVector3D baseColorFactor{1.0f, 1.0f, 1.0f};
    float alphaFactor = 1.0f;
    float alphaCutoff = 0.5f;
    Tile3DAlphaMode alphaMode = Tile3DAlphaMode::Opaque;
    bool doubleSided = false;
    bool unlit = false;
    bool hasTexture = false;
    QImage baseColorTexture;
    float uvOffset[2] = {0.0f, 0.0f};
    float uvScale[2] = {1.0f, 1.0f};
};

struct Tile3DMeshPrimitive {
    std::vector<Tile3DVertex> vertices;
    std::vector<uint32_t> indices;
    Tile3DMaterial material;
    AABB bounds;
};

struct Tile3DPoint {
    float px = 0, py = 0, pz = 0;
    unsigned char r = 255, g = 255, b = 255, a = 255;
    signed char nx = 0, ny = 0, nz = 127;
};

struct Tile3DContent {
    enum class Kind { Mesh, Instanced, PointCloud };
    Kind kind = Kind::Mesh;
    std::vector<Tile3DMeshPrimitive> primitives;
    std::vector<Mat4d> instanceTransforms;
    std::vector<Tile3DPoint> points;
    Mat4d contentToTile;
    QStringList unsupportedExtensions;
    QString sourceUri;
};

struct GltfLoadOptions {
    /** Resolve an external resource URI (local file or prefetched bytes). Return empty on failure. */
    std::function<QByteArray(const QUrl&)> resolveResource;
    /** Optional batch resolver: fetch several external URIs concurrently (keyed by URL string). */
    std::function<QHash<QString, QByteArray>(const QVector<QUrl>&)> resolveResources;
    /** Tileset asset.gltfUpAxis: "Y" (default) rotates glTF Y-up into Z-up, "Z" leaves it unchanged. */
    QString gltfUpAxis = QStringLiteral("Y");
};

/** Parse GLB (binary glTF 2.0). */
bool parseGlb(const QByteArray& glb,
              const QUrl& baseUrl,
              QSharedPointer<Tile3DContent>& out,
              QString* error = nullptr,
              const GltfLoadOptions& options = GltfLoadOptions());

/** Parse JSON glTF 2.0 with optional BIN chunk (for buffer 0 without uri). */
bool parseGltfJson(const QByteArray& json,
                   const QByteArray& bin,
                   const QUrl& baseUrl,
                   QSharedPointer<Tile3DContent>& out,
                   QString* error = nullptr,
                   const GltfLoadOptions& options = GltfLoadOptions());

/**
 * Parse any supported 3D Tiles tile content: b3dm, i3dm, pnts, cmpt or raw GLB/glTF.
 */
bool parseTileContent(const QByteArray& data,
                      const QUrl& contentUrl,
                      QSharedPointer<Tile3DContent>& out,
                      QString* error = nullptr,
                      const GltfLoadOptions& options = GltfLoadOptions());

/** Transform all vertex positions/instances/points by a double matrix (used by cmpt merge). */
void bakeContentTransform(Tile3DContent& content, const Mat4d& transform);

/** Read a little-endian helper for tests/parsers. */
quint32 readU32LE(const QByteArray& data, int offset, bool* ok = nullptr);
double readF64LE(const QByteArray& data, int offset, bool* ok = nullptr);

} // namespace source
} // namespace maplite
