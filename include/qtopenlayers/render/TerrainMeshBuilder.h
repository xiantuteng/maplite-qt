#pragma once

#include "qtopenlayers/core/Extent.h"
#include "qtopenlayers/core/Types.h"
#include "qtopenlayers/source/TerrainSource.h"

#include <QVector>
#include <QVector3D>

namespace ol {
namespace render {

struct TerrainVertex {
    float x = 0.f;
    float y = 0.f;
    float z = 0.f;
    float nx = 0.f;
    float ny = 0.f;
    float nz = 1.f;
    float u = 0.f;
    float v = 0.f;
};

struct TerrainMesh {
    QVector<TerrainVertex> vertices;
    QVector<uint32_t> indices;
};

struct TerrainMeshOptions {
    int resolution = 33; // N x N samples per tile => (N)x(N) quads if N>=2
    double verticalExaggeration = 1.5;
    double skirtDepth = -1.0; // <0 => auto from tile span
    QString projectionCode = QStringLiteral("EPSG:3857");
    double centerLatDeg = 0.0; // for mercator scale correction
};

class TerrainMeshBuilder {
public:
    static TerrainMesh buildTileMesh(const TileCoord& coord,
                                     const Extent& tileExtentMercator,
                                     const source::TerrainSource& terrain,
                                     const TerrainMeshOptions& options = {});
};

} // namespace render
} // namespace ol
