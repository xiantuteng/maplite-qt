#pragma once

#include "qtopenlayers/core/Extent.h"
#include "qtopenlayers/core/Types.h"

#include <QString>
#include <QVector>
#include <cmath>

namespace ol {

/**
 * Tile pyramid definition for a projection (origin, extent, resolutions, tile size).
 * Matches OpenLayers ol/tilegrid/TileGrid semantics closely enough for XYZ/TMS.
 */
class TileGrid {
public:
    TileGrid() = default;

    TileGrid(const Extent& extent,
             const Coordinate& origin,
             const QVector<double>& resolutions,
             int tileSize = 256)
        : extent_(extent)
        , origin_(origin)
        , resolutions_(resolutions)
        , tileSize_(tileSize)
    {
    }

    static TileGrid createXYZ(const Extent& extent,
                              int maxZoom = 22,
                              int tileSize = 256,
                              const Coordinate& origin = Coordinate());

    static TileGrid createForProjection(const QString& code,
                                        int maxZoom = 22,
                                        int tileSize = 256);

    const Extent& extent() const { return extent_; }
    const Coordinate& origin() const { return origin_; }
    const QVector<double>& resolutions() const { return resolutions_; }
    int tileSize() const { return tileSize_; }
    int minZoom() const { return 0; }
    int maxZoom() const { return std::max(0, static_cast<int>(resolutions_.size()) - 1); }

    double resolution(int z) const
    {
        if (z < 0 || z >= resolutions_.size()) {
            return 0.0;
        }
        return resolutions_.at(z);
    }

    /** Best zoom whose resolution is <= desired (or maxZoom). */
    int zoomForResolution(double desired) const;

    Extent tileExtent(const TileCoord& coord) const;

    /** Inclusive tile range covering extent at zoom z. */
    void tileRangeForExtent(const Extent& extent, int z, int& minX, int& maxX, int& minY, int& maxY) const;

    TileCoord tileCoordForCoord(double x, double y, int z) const;

private:
    Extent extent_;
    Coordinate origin_;
    QVector<double> resolutions_;
    int tileSize_ = 256;
};

} // namespace ol
