#include "qtopenlayers/core/TileGrid.h"
#include "qtopenlayers/core/Projection.h"

#include <algorithm>
#include <cmath>

namespace ol {

TileGrid TileGrid::createXYZ(const Extent& extent,
                             int maxZoom,
                             int tileSize,
                             const Coordinate& originIn)
{
    Coordinate origin = originIn;
    if (!origin.isFinite() || (origin.x == 0.0 && origin.y == 0.0 && !origin.hasZ)) {
        // OpenLayers default: top-left of extent.
        origin = Coordinate(extent.minX, extent.maxY);
    }

    const double maxRes = std::max(extent.width() / static_cast<double>(tileSize),
                                   extent.height() / static_cast<double>(tileSize));
    QVector<double> resolutions;
    resolutions.reserve(maxZoom + 1);
    for (int z = 0; z <= maxZoom; ++z) {
        resolutions.push_back(maxRes / std::pow(2.0, z));
    }
    return TileGrid(extent, origin, resolutions, tileSize);
}

TileGrid TileGrid::createForProjection(const QString& code, int maxZoom, int tileSize)
{
    const proj::Projection proj = proj::ProjectionRegistry::instance().get(code);
    if (proj.isValid() && !proj.tileGrid().resolutions().isEmpty()) {
        return proj.tileGrid();
    }

    if (code.compare(QStringLiteral("EPSG:4326"), Qt::CaseInsensitive) == 0) {
        // Global Plate Carrée: 2x1 tiles at zoom 0.
        const Extent e = Extent::world4326();
        Coordinate origin(e.minX, e.maxY);
        QVector<double> resolutions;
        resolutions.reserve(maxZoom + 1);
        const double maxRes = 180.0 / static_cast<double>(tileSize); // 360/2 / tileSize
        for (int z = 0; z <= maxZoom; ++z) {
            resolutions.push_back(maxRes / std::pow(2.0, z));
        }
        return TileGrid(e, origin, resolutions, tileSize);
    }

    // Default: Web Mercator square world.
    return createXYZ(Extent::world3857(), maxZoom, tileSize,
                     Coordinate(-proj::kHalfWorld3857, proj::kHalfWorld3857));
}

int TileGrid::zoomForResolution(double desired) const
{
    if (resolutions_.isEmpty()) {
        return 0;
    }
    int best = maxZoom();
    for (int z = 0; z < resolutions_.size(); ++z) {
        if (resolutions_.at(z) <= desired) {
            best = z;
            break;
        }
    }
    return best;
}

Extent TileGrid::tileExtent(const TileCoord& coord) const
{
    if (coord.z < 0 || coord.z >= resolutions_.size()) {
        return Extent::empty();
    }
    const double res = resolutions_.at(coord.z);
    const double size = static_cast<double>(tileSize_) * res;
    const double minX = origin_.x + coord.x * size;
    const double maxY = origin_.y - coord.y * size;
    return Extent(minX, maxY - size, minX + size, maxY);
}

void TileGrid::tileRangeForExtent(const Extent& extent, int z,
                                  int& minX, int& maxX, int& minY, int& maxY) const
{
    if (z < 0 || z >= resolutions_.size() || extent.isEmpty()) {
        minX = maxX = minY = maxY = 0;
        return;
    }
    const double res = resolutions_.at(z);
    const double size = static_cast<double>(tileSize_) * res;

    // Half-open tile ranges: include tiles that intersect extent, excluding
    // the empty tile that starts exactly at the max edge.
    minX = static_cast<int>(std::floor((extent.minX - origin_.x) / size));
    maxX = static_cast<int>(std::ceil((extent.maxX - origin_.x) / size) - 1);
    // Origin is top-left; y increases downward in tile space.
    minY = static_cast<int>(std::floor((origin_.y - extent.maxY) / size));
    maxY = static_cast<int>(std::ceil((origin_.y - extent.minY) / size) - 1);

    if (maxX < minX) {
        std::swap(minX, maxX);
    }
    if (maxY < minY) {
        std::swap(minY, maxY);
    }
}

TileCoord TileGrid::tileCoordForCoord(double x, double y, int z) const
{
    TileCoord c;
    c.z = z;
    if (z < 0 || z >= resolutions_.size()) {
        return c;
    }
    const double res = resolutions_.at(z);
    const double size = static_cast<double>(tileSize_) * res;
    c.x = static_cast<int>(std::floor((x - origin_.x) / size));
    c.y = static_cast<int>(std::floor((origin_.y - y) / size));
    return c;
}

} // namespace ol
