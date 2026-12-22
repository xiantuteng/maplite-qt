#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"
#include "maplite/source/MBTilesTileSource.h"

#include <QCache>
#include <QHash>
#include <QImage>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <cstdint>
#include <memory>
#include <vector>

namespace maplite {
namespace source {

class TerrainSource {
public:
    virtual ~TerrainSource() = default;
    virtual bool isValid() const = 0;
    virtual Extent extentWgs84() const = 0;
    virtual float minElevation() const = 0;
    virtual float maxElevation() const = 0;
    virtual bool sampleElevation(double lonDeg, double latDeg, float& outElev) const = 0;
    virtual uint64_t revision() const = 0;
    /**
     * Local invalidation version for a rendered XYZ tile.
     * Defaults to the global revision() for non-tiled sources.
     * Online sources include the tile, the fallback ancestor actually used,
     * and immediate neighbors needed for border sampling.
     */
    virtual uint64_t localRevision(const TileCoord& /*coord*/) const { return revision(); }
    /**
     * True when this tile or a fallback ancestor can provide elevation samples.
     * Non-tiled sources default to isValid().
     */
    virtual bool hasElevationForTile(const TileCoord& /*coord*/) const { return isValid(); }
    /**
     * Sample a regular n×n grid covering the XYZ tile (row 0 = north, u/v in [0,1]).
     * outValid may be null. Returns true if any sample succeeded.
     */
    virtual bool sampleTileGrid(const TileCoord& coord, int n, float* outElev,
                                quint8* outValid = nullptr) const;
    /**
     * Sample a regular n×n grid covering the XYZ tile extended by `margin`
     * (tile fractions, e.g. 1/segments) on every side: u/v run from -margin to
     * 1+margin, row 0 = north. Used to compute seamless normals across tile
     * borders with symmetric central differences.
     */
    virtual bool sampleTileGridWithMargin(const TileCoord& coord, int n, double margin,
                                          float* outElev, quint8* outValid = nullptr) const;
    /** Hint to async/tiled sources that a tile at the given XYZ coord will be needed. */
    virtual void prefetchTile(const TileCoord& /*coord*/) const {}
    /** Hint for the active rendering zoom level used during sampling. */
    virtual void setActiveZoomHint(int /*zoom*/) {}
};

class AsciiGridTerrainSource : public TerrainSource {
public:
    bool load(const QString& filePath);
    bool loadFromString(const QString& ascii);

    bool isValid() const override { return valid_; }
    Extent extentWgs84() const override { return extent_; }
    float minElevation() const override { return minElev_; }
    float maxElevation() const override { return maxElev_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return revision_; }

private:
    bool parse(const QString& text);

    bool valid_ = false;
    int ncols_ = 0;
    int nrows_ = 0;
    double xll_ = 0.0;
    double yll_ = 0.0;
    double cellsize_ = 1.0;
    bool corner_ = true;
    float nodata_ = -9999.f;
    std::vector<float> data_;
    Extent extent_;
    float minElev_ = 0.f;
    float maxElev_ = 0.f;
    uint64_t revision_ = 0;
};

class HeightmapTerrainSource : public TerrainSource {
public:
    enum class Encoding { Grayscale, Terrarium };

    bool load(const QImage& image,
              const Extent& extentWgs84,
              Encoding encoding,
              float minElev = 0.f,
              float maxElev = 1000.f);

    bool isValid() const override { return valid_; }
    Extent extentWgs84() const override { return extent_; }
    float minElevation() const override { return minElev_; }
    float maxElevation() const override { return maxElev_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return revision_; }

private:
    float decodePixel(const QRgb pixel) const;

    bool valid_ = false;
    QImage image_;
    Extent extent_;
    Encoding encoding_ = Encoding::Grayscale;
    float minElev_ = 0.f;
    float maxElev_ = 1000.f;
    uint64_t revision_ = 0;
};

class ProceduralTerrainSource : public TerrainSource {
public:
    explicit ProceduralTerrainSource(float amplitude = 800.f);

    bool isValid() const override { return true; }
    Extent extentWgs84() const override { return Extent::world4326(); }
    float minElevation() const override { return -amplitude_; }
    float maxElevation() const override { return amplitude_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return 1; }

private:
    float amplitude_ = 800.f;
};

/**
 * Global online elevation tile source (AWS Terrarium PNG by default).
 * Tiles are fetched asynchronously, cached in memory and optionally in MBTiles,
 * and decoded with bilinear interpolation (falling back to coarser cached ancestors).
 */
class OnlineTerrainSource : public QObject, public TerrainSource {
    Q_OBJECT
public:
    explicit OnlineTerrainSource(QObject* parent = nullptr);

    static QString defaultTerrariumUrl();

    void setUrlTemplate(const QString& urlTemplate);
    QString urlTemplate() const { return urlTemplate_; }

    void setEnabled(bool enabled);
    bool isEnabled() const { return enabled_; }

    void setOfflineMode(bool offline);
    bool offlineMode() const { return offlineMode_; }

    void setMaxZoom(int maxZoom);
    int maxZoom() const { return maxZoom_; }

    void setActiveZoom(int z);
    int activeZoom() const { return activeZoom_; }

    void setMemoryCacheCapacity(int tiles);
    void setDiskCacheEnabled(bool enabled);
    bool diskCacheEnabled() const { return diskCacheEnabled_; }

    void setCacheDirectory(const QString& dir);
    QString cacheDirectory() const;
    QString cacheFilePath() const;

    /** Trigger async fetch for the given XYZ tile if not already cached/inflight. */
    void requestTile(const TileCoord& coord);

    bool isValid() const override { return enabled_; }
    Extent extentWgs84() const override { return Extent::world4326(); }
    float minElevation() const override { return -11000.f; }
    float maxElevation() const override { return 9000.f; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return revision_; }
    uint64_t localRevision(const TileCoord& coord) const override;
    bool hasElevationForTile(const TileCoord& coord) const override;
    bool sampleTileGrid(const TileCoord& coord, int n, float* outElev,
                        quint8* outValid = nullptr) const override;
    bool sampleTileGridWithMargin(const TileCoord& coord, int n, double margin,
                                  float* outElev, quint8* outValid = nullptr) const override;
    void prefetchTile(const TileCoord& coord) const override;
    void setActiveZoomHint(int zoom) override { setActiveZoom(zoom); }

signals:
    void tileReady(maplite::TileCoord coord);
    void tileFailed(maplite::TileCoord coord, QString error);

private slots:
    void onNetworkFinished();

private:
    static quint64 tileKey(int z, int x, int y);
    static quint64 tileKey(const TileCoord& coord);
    struct CachedTerrainTile {
        QImage image;
        uint64_t version = 0;
    };

    TileCoord clampCoord(const TileCoord& coord) const;
    TileCoord spatialCoord(const TileCoord& coord) const;
    int elevationQueryZoom() const;
    TileCoord elevationQueryTile(const TileCoord& coord) const;
    QString urlForCoord(const TileCoord& coord) const;
    bool ensureCacheOpen() const;
    void closeCache() const;
    void drainPendingQueue();
    void fetchNetwork(const TileCoord& coord);
    void storeDecodedTile(const TileCoord& coord, const QImage& img);
    void bumpLocalEpoch();
    uint64_t dataVersion(const TileCoord& coord) const;
    const CachedTerrainTile* cachedTile(int z, int x, int y) const;
    const QImage* cachedImage(int z, int x, int y) const;
    bool sampleFromImage(const QImage& img, double fx, double fy, float& outElev) const;
    bool sampleAtTileCoords(double gx, double gy, int z, float& outElev) const;
    bool globalTileCoordsFromLonLat(double lonDeg, double latDeg, int z,
                                    double& gx, double& gy) const;

    QString urlTemplate_;
    bool enabled_ = true;
    bool offlineMode_ = false;
    bool diskCacheEnabled_ = true;
    int maxZoom_ = 12;
    int activeZoom_ = 4;
    int maxConcurrent_ = 6;
    QString cacheDirectory_;
    mutable MBTilesTileSource mbtilesCache_;
    mutable QString openCachePath_;
    mutable QCache<quint64, CachedTerrainTile> memoryCache_;
    QNetworkAccessManager* nam_ = nullptr;
    QHash<quint64, TileCoord> inflight_;
    QList<TileCoord> pendingQueue_;
    QSet<quint64> pendingKeys_;
    QSet<quint64> failedKeys_;
    uint64_t revision_ = 1;
    uint64_t generation_ = 0;
    uint64_t localEpoch_ = 1;
    uint64_t versionClock_ = 1;
};

#if defined(MLQT_HAVE_GDAL) && MLQT_HAVE_GDAL
class GdalTerrainSource : public TerrainSource {
public:
    bool load(const QString& filePath);
    bool isValid() const override { return valid_; }
    Extent extentWgs84() const override { return extent_; }
    float minElevation() const override { return minElev_; }
    float maxElevation() const override { return maxElev_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return revision_; }

private:
    bool valid_ = false;
    std::vector<float> data_;
    int width_ = 0;
    int height_ = 0;
    double geoTransform_[6] = {0, 1, 0, 0, 0, -1};
    Extent extent_;
    float minElev_ = 0.f;
    float maxElev_ = 0.f;
    float nodata_ = -9999.f;
    uint64_t revision_ = 0;
};
#endif

} // namespace source
} // namespace maplite
