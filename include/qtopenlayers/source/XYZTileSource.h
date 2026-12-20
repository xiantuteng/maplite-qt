#pragma once

#include "qtopenlayers/core/Types.h"
#include "qtopenlayers/source/MBTilesTileSource.h"
#include "qtopenlayers/source/ProceduralTileGenerator.h"

#include <QCache>
#include <QHash>
#include <QImage>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <cstdint>

namespace ol {
namespace source {

enum class BaseMapPreset {
    OpenStreetMap = 0,
    EsriWorldImagery,
    ArcGISWorldStreet,
    OfflineGrid,
    MapLibreVector,
    CartoVoyager
};

class XYZTileSource : public QObject {
    Q_OBJECT
public:
    explicit XYZTileSource(QObject* parent = nullptr);

    void setUrlTemplate(const QString& urlTemplate);
    QString urlTemplate() const { return urlTemplate_; }

    void setPreset(BaseMapPreset preset);
    BaseMapPreset preset() const { return preset_; }

    void setOfflineMode(bool offline);
    bool offlineMode() const { return offlineMode_; }

    void setMemoryCacheCapacity(int tiles);
    void setDiskCacheEnabled(bool enabled);
    bool diskCacheEnabled() const { return diskCacheEnabled_; }

    /** Set custom directory where per-layer MBTiles cache files are stored. Empty uses default. */
    void setCacheDirectory(const QString& dir);
    QString cacheDirectory() const;
    /** Full path of the MBTiles cache file for the current layer/preset. */
    QString cacheFilePath() const;

    QString projectionCode() const { return projectionCode_; }
    void setProjectionCode(const QString& code) { projectionCode_ = code; }

    /** Synchronously resolve a tile (memory/disk/procedural). May trigger network fetch. */
    QImage getTile(const TileCoord& coord);

    /** Return tile image only if already present in memory cache (never touches disk or network). */
    QImage getMemoryCachedTile(const TileCoord& coord) const;

    /** Update the current viewport center tile used to prioritize pending requests. */
    void setFocusTile(int z, double centerTileX, double centerTileY);

    /** Request async load; emits tileReady when available. Lower priority loads first. */
    void requestTile(const TileCoord& coord, double priority = 0.0);

    static QString presetUrl(BaseMapPreset preset);

signals:
    void tileReady(ol::TileCoord coord, QImage image);
    void tileFailed(ol::TileCoord coord, QString error);
    void offlineModeChanged(bool offline);
    void sourceChanged();

private slots:
    void onNetworkFinished();
    void processNextDiskTile();

private:
    struct PendingRequest {
        TileCoord coord;
        QString key;
        double priority = 0.0;
    };

    QString sourceId() const;
    QString cacheKey(const TileCoord& coord) const;
    QString diskPath(const TileCoord& coord) const;
    bool ensureCacheOpen() const;
    void closeCache() const;
    bool hasDiskTile(const TileCoord& coord) const;
    QImage loadFromDisk(const TileCoord& coord) const;
    void saveToDisk(const TileCoord& coord, const QByteArray& rawData) const;
    void saveToDisk(const TileCoord& coord, const QImage& image) const;
    void fetchNetwork(const TileCoord& coord);
    void scheduleDiskLoad();
    void reprioritizePending();
    double computePriority(const TileCoord& coord) const;
    void drainPendingQueue();
    void resetCacheForSourceChange();
    QImage makeFallback(const TileCoord& coord) const;

    QString urlTemplate_;
    BaseMapPreset preset_ = BaseMapPreset::OpenStreetMap;
    bool offlineMode_ = false;
    bool diskCacheEnabled_ = true;
    QString cacheDirectory_;
    mutable MBTilesTileSource mbtilesCache_;
    mutable QString openCachePath_;
    QString projectionCode_ = QStringLiteral("EPSG:3857");
    QCache<QString, QImage> memoryCache_;
    QNetworkAccessManager* nam_ = nullptr;
    QHash<QString, TileCoord> inflight_;
    QList<PendingRequest> pendingQueue_;
    QSet<QString> pendingKeys_;
    QList<PendingRequest> pendingDiskQueue_;
    QSet<QString> pendingDiskKeys_;
    bool diskTimerScheduled_ = false;
    int focusZ_ = -1;
    double focusTileX_ = 0.0;
    double focusTileY_ = 0.0;
    QSet<QString> recentFailures_;
    uint64_t generation_ = 0;
    int consecutiveFailures_ = 0;
    int maxConcurrent_ = 8;
};

} // namespace source
} // namespace ol
