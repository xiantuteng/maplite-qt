#include "qtopenlayers/render/TerrainMeshBuilder.h"
#include "qtopenlayers/core/Projection.h"

#include <QtMath>
#include <algorithm>
#include <cmath>

namespace ol {
namespace render {

TerrainMesh TerrainMeshBuilder::buildTileMesh(const TileCoord& coord,
                                              const Extent& tileExtentMercator,
                                              const source::TerrainSource& terrain,
                                              const TerrainMeshOptions& options)
{
    Q_UNUSED(coord);
    TerrainMesh mesh;
    const int n = std::max(2, options.resolution);
    const double scaleZ = options.verticalExaggeration
        / std::max(1e-6, proj::mercatorScaleAtLat(options.centerLatDeg));

    const double skirt = (options.skirtDepth < 0.0)
        ? -0.05 * std::max(tileExtentMercator.width(), tileExtentMercator.height())
        : options.skirtDepth;

    // Grid vertices (no skirt yet).
    QVector<TerrainVertex> grid;
    grid.resize(n * n);
    for (int j = 0; j < n; ++j) {
        const double ty = static_cast<double>(j) / (n - 1);
        for (int i = 0; i < n; ++i) {
            const double tx = static_cast<double>(i) / (n - 1);
            const double mx = tileExtentMercator.minX + tx * tileExtentMercator.width();
            const double my = tileExtentMercator.maxY - ty * tileExtentMercator.height();
            const Coordinate lonLat = proj::toLonLat(Coordinate(mx, my));
            float elev = 0.f;
            terrain.sampleElevation(lonLat.x, lonLat.y, elev);

            TerrainVertex v;
            v.x = static_cast<float>(mx);
            v.y = static_cast<float>(my);
            v.z = static_cast<float>(elev * scaleZ);
            v.u = static_cast<float>(tx);
            v.v = static_cast<float>(ty);
            grid[j * n + i] = v;
        }
    }

    // Normals via central differences.
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            const TerrainVertex& c = grid[j * n + i];
            const TerrainVertex& l = grid[j * n + std::max(i - 1, 0)];
            const TerrainVertex& r = grid[j * n + std::min(i + 1, n - 1)];
            const TerrainVertex& d = grid[std::max(j - 1, 0) * n + i];
            const TerrainVertex& u = grid[std::min(j + 1, n - 1) * n + i];
            const QVector3D dx(r.x - l.x, r.y - l.y, r.z - l.z);
            const QVector3D dy(u.x - d.x, u.y - d.y, u.z - d.z);
            QVector3D normal = QVector3D::crossProduct(dx, dy);
            if (normal.lengthSquared() < 1e-12f) {
                normal = QVector3D(0, 0, 1);
            } else {
                normal.normalize();
            }
            // Ensure upward-ish (positive Z in local mercator frame).
            if (normal.z() < 0) {
                normal = -normal;
            }
            TerrainVertex& v = grid[j * n + i];
            v.nx = normal.x();
            v.ny = normal.y();
            v.nz = normal.z();
        }
    }

    mesh.vertices = grid;
    mesh.indices.reserve((n - 1) * (n - 1) * 6);
    for (int j = 0; j < n - 1; ++j) {
        for (int i = 0; i < n - 1; ++i) {
            const uint32_t i00 = static_cast<uint32_t>(j * n + i);
            const uint32_t i10 = static_cast<uint32_t>(j * n + i + 1);
            const uint32_t i01 = static_cast<uint32_t>((j + 1) * n + i);
            const uint32_t i11 = static_cast<uint32_t>((j + 1) * n + i + 1);
            mesh.indices << i00 << i01 << i10;
            mesh.indices << i10 << i01 << i11;
        }
    }

    // Skirts along four borders.
    auto addSkirtEdge = [&](const QVector<int>& edgeIndices, bool reverse) {
        const int base = mesh.vertices.size();
        for (int idx : edgeIndices) {
            TerrainVertex top = mesh.vertices[idx];
            TerrainVertex bottom = top;
            bottom.z += static_cast<float>(skirt);
            bottom.nx = 0;
            bottom.ny = 0;
            bottom.nz = -1;
            mesh.vertices.push_back(top);
            mesh.vertices.push_back(bottom);
        }
        for (int k = 0; k + 1 < edgeIndices.size(); ++k) {
            const uint32_t t0 = static_cast<uint32_t>(base + 2 * k);
            const uint32_t b0 = t0 + 1;
            const uint32_t t1 = static_cast<uint32_t>(base + 2 * (k + 1));
            const uint32_t b1 = t1 + 1;
            if (!reverse) {
                mesh.indices << t0 << b0 << t1;
                mesh.indices << t1 << b0 << b1;
            } else {
                mesh.indices << t0 << t1 << b0;
                mesh.indices << t1 << b1 << b0;
            }
        }
    };

    QVector<int> topRow, bottomRow, leftCol, rightCol;
    for (int i = 0; i < n; ++i) {
        topRow << i;
        bottomRow << (n - 1) * n + i;
    }
    for (int j = 0; j < n; ++j) {
        leftCol << j * n;
        rightCol << j * n + (n - 1);
    }
    addSkirtEdge(topRow, false);
    addSkirtEdge(bottomRow, true);
    addSkirtEdge(leftCol, true);
    addSkirtEdge(rightCol, false);

    return mesh;
}

} // namespace render
} // namespace ol
