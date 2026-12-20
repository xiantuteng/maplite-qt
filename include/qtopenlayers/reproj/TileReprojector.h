#pragma once

#include "qtopenlayers/core/Extent.h"
#include "qtopenlayers/core/TileGrid.h"
#include "qtopenlayers/core/Types.h"

#include <QCache>
#include <QHash>
#include <QImage>
#include <QString>
#include <functional>

namespace ol {
namespace reproj {

struct ReprojectRequest {
    QString srcProjection;
    QString dstProjection;
    TileGrid srcGrid;
    TileGrid dstGrid;
    TileCoord dstCoord;
    int tileSize = 256;
};

/**
 * Callback that returns a source tile image in srcProjection / srcGrid coordinates.
 * Return a null QImage if unavailable.
 */
using SourceTileProvider = std::function<QImage(const TileCoord& srcCoord)>;

struct ReprojectedTileCacheKey {
    QString srcProjection;
    QString dstProjection;
    int z = 0;
    int x = 0;
    int y = 0;

    bool operator==(const ReprojectedTileCacheKey& o) const
    {
        return z == o.z && x == o.x && y == o.y && srcProjection == o.srcProjection
            && dstProjection == o.dstProjection;
    }
};

inline uint qHash(const ReprojectedTileCacheKey& k, uint seed = 0)
{
    seed = ::qHash(k.srcProjection, seed);
    seed = ::qHash(k.dstProjection, seed);
    seed = ::qHash(static_cast<quint64>(k.z) << 48
                       | (static_cast<quint64>(static_cast<quint32>(k.x)) << 24)
                       | static_cast<quint64>(static_cast<quint32>(k.y) & 0xFFFFFF),
                   seed);
    return seed;
}

class ReprojectedTileCache {
public:
    explicit ReprojectedTileCache(int capacity = 128);

    void setCapacity(int capacity);
    int capacity() const { return cache_.maxCost(); }
    int size() const { return cache_.size(); }
    void clear();

    bool contains(const ReprojectedTileCacheKey& key) const;
    QImage get(const ReprojectedTileCacheKey& key) const;
    void put(const ReprojectedTileCacheKey& key, const QImage& image);

private:
    QCache<ReprojectedTileCacheKey, QImage> cache_;
};

/**
 * Client-side tile reprojection engine (OpenLayers-style ol/reproj/Tile).
 * Builds a control grid in destination tile space, inverse-projects into source,
 * and bilinear-samples covering source tiles.
 */
class TileReprojector {
public:
    TileReprojector();

    ReprojectedTileCache& cache() { return cache_; }
    const ReprojectedTileCache& cache() const { return cache_; }

    /**
     * Reproject one destination tile. Uses cache when possible.
     * Returns an ARGB32 image of request.tileSize (transparent where uncovered).
     */
    QImage reproject(const ReprojectRequest& request, const SourceTileProvider& provider);

    /**
     * Determine source zoom and covering tile range for a destination tile.
     */
    static void sourceCoverage(const ReprojectRequest& request,
                               int& srcZ,
                               int& minX,
                               int& maxX,
                               int& minY,
                               int& maxY);

    /** Sample destination pixel center -> source projection coordinate. */
    static Coordinate dstPixelToSrcCoord(const ReprojectRequest& request, double px, double py);

private:
    QImage renderTile(const ReprojectRequest& request, const SourceTileProvider& provider) const;
    static QRgb sampleBilinear(const QImage& img, double u, double v);

    ReprojectedTileCache cache_;
};

} // namespace reproj
} // namespace ol
