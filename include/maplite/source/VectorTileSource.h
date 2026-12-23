#pragma once

#include "maplite/core/TileGrid.h"
#include "maplite/core/Types.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/source/MBTilesTileSource.h"
#include "maplite/source/OfflineDirectoryTileSource.h"
#include "maplite/source/TileCoord.h"
#include "maplite/source/TileSource.h"

#include <QCache>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>

namespace maplite {
namespace source {

enum class VectorTileFormat {
    Mvt = 0,
    GeoJson = 1
};

/**
 * 矢量瓦片数据源（对标 OpenLayers VectorTileSource / MVT/GeoJSON 瓦片）。
 * 支持离线目录、MBTiles、异步 HTTP(S) 瓦片模板、自定义加载函数、
 * 失败指数退避重试、内存/磁盘缓存与统一加载生命周期事件。
 */
class VectorTileSource : public QObject {
    Q_OBJECT
public:
    explicit VectorTileSource(QObject* parent = nullptr);
    ~VectorTileSource() override;

    void setUrlTemplate(const QString& urlTemplate);
    QString urlTemplate() const { return urlTemplate_; }
    void setOfflineDirectory(const QString& directory,
                             const QString& pathTemplate = QStringLiteral("{z}/{x}/{y}.mvt"));
    bool setMbtiles(const QString& filePath);

    void setFormat(VectorTileFormat format);
    VectorTileFormat format() const { return format_; }

    /** 瓦片网格/投影配置（自定义 512、度制/4326 等）；为空时按 projectionCode 自动生成。 */
    void setProjectionCode(const QString& code);
    QString projectionCode() const { return projectionCode_; }
    void setTileGrid(const TileGrid& grid);
    TileGrid tileGrid() const { return tileGrid_; }
    TileGrid effectiveTileGrid() const;

    /** 同步解析瓦片（内存/磁盘/离线目录/MBTiles）；网络源未加载时返回空瓦片。 */
    format::MvtTile getTile(const TileCoord& coord) const;
    format::MvtTile getMemoryCachedTile(const TileCoord& coord) const;
    bool hasTile(const TileCoord& coord) const;

    /** 异步请求网络瓦片（缓存命中/离线源时为空操作）。 */
    void requestTile(const TileCoord& coord, double priority = 0.0);
    void setFocusTile(int z, double centerTileX, double centerTileY);
    void cancelPendingLoads();
    bool isLoading() const { return !loadingKeys_.isEmpty(); }
    int pendingCount() const { return pendingQueue_.size() + inflight_.size(); }

    /** 将瓦片要素转换到地图坐标（数据源投影），包含 `_sourceLayer` / `_tile` 属性。 */
    QVector<std::shared_ptr<Feature>> featuresForTile(const TileCoord& coord) const;

    // 网络/缓存配置 -------------------------------------------------------
    void setTileLoadFunction(TileLoadFunction function);
    TileLoadFunction tileLoadFunction() const { return loadFunction_; }
    bool hasCustomTileLoadFunction() const { return static_cast<bool>(loadFunction_); }
    void setRequestHeaders(const QList<QPair<QByteArray, QByteArray>>& headers);
    QList<QPair<QByteArray, QByteArray>> requestHeaders() const { return requestHeaders_; }
    void setRequestTimeoutMs(int ms);
    int requestTimeoutMs() const { return requestTimeoutMs_; }
    void setRetryBackoff(int initialDelayMs, int maxDelayMs);
    int retryInitialDelayMs() const { return retryInitialDelayMs_; }
    int retryMaxDelayMs() const { return retryMaxDelayMs_; }
    void setMaxConcurrentRequests(int count);
    int maxConcurrentRequests() const { return maxConcurrent_; }
    void setMemoryCacheCapacity(int tiles);
    void setDiskCacheEnabled(bool enabled);
    bool diskCacheEnabled() const { return diskCacheEnabled_; }
    void setCacheDirectory(const QString& dir);
    QString cacheDirectory() const;
    QString cacheFilePath() const;

signals:
    void changed();
    void tileReady(maplite::TileCoord coord);
    void tileFailed(maplite::TileCoord coord, QString error);
    void tileRetryRequested();
    void loadStarted();
    void loadProgress(int loaded, int total);
    void loadEnded();
    void tileLoadStarted(maplite::TileCoord coord);
    void tileLoadEnded(maplite::TileCoord coord);

private slots:
    void onNetworkFinished();

private:
    struct PendingRequest {
        TileCoord coord;
        QString key;
        double priority = 0.0;
    };
    struct FailedRequest {
        int attempts = 0;
        qint64 nextRetryMs = 0;
    };

    QString cacheKey(const TileCoord& coord) const;
    QString urlForCoord(const TileCoord& coord) const;
    QString sourceId() const;
    QByteArray loadLocalRaw(const TileCoord& coord) const;
    format::MvtTile decodeTile(const QByteArray& raw) const;
    void fetchNetwork(const TileCoord& coord);
    void completeTile(const TileCoord& coord, const QString& key,
                      const QByteArray& rawData, const QString& networkError);
    void drainPendingQueue();
    void resetSourceState();
    void noteFailure(const QString& key);
    void scheduleRetryWake(qint64 delayMs);
    void notifyQueued(const QString& key, const TileCoord& coord);
    void notifyFinished(const QString& key, const TileCoord& coord);
    void notifyDropped(const QString& key);
    bool ensureDiskCacheOpen() const;
    void closeDiskCache() const;
    void saveRawToDisk(const TileCoord& coord, const QByteArray& raw) const;
    QByteArray loadRawFromDisk(const TileCoord& coord) const;
    bool isLocalSource() const;

    VectorTileFormat format_ = VectorTileFormat::Mvt;
    QString urlTemplate_;
    QString projectionCode_ = QStringLiteral("EPSG:3857");
    TileGrid tileGrid_;
    std::unique_ptr<OfflineDirectoryTileSource> directory_;
    std::unique_ptr<MBTilesTileSource> mbtiles_;
    mutable QCache<QString, format::MvtTile> cache_;

    QNetworkAccessManager* nam_ = nullptr;
    TileLoadFunction loadFunction_;
    QList<QPair<QByteArray, QByteArray>> requestHeaders_;
    int requestTimeoutMs_ = 15000;
    int retryInitialDelayMs_ = 500;
    int retryMaxDelayMs_ = 30000;
    int maxConcurrent_ = 6;
    bool diskCacheEnabled_ = true;
    QString cacheDirectory_;
    mutable MBTilesTileSource diskCache_;
    mutable QString openDiskPath_;

    QHash<QString, TileCoord> inflight_;
    QSet<QString> pendingKeys_;
    QList<PendingRequest> pendingQueue_;
    QHash<QString, FailedRequest> failedRequests_;
    QElapsedTimer retryClock_;
    QTimer* retryTimer_ = nullptr;
    int focusZ_ = -1;
    double focusTileX_ = 0.0;
    double focusTileY_ = 0.0;

    QSet<QString> loadingKeys_;
    int loadingTotal_ = 0;
    int loadingDone_ = 0;
    uint64_t generation_ = 0;
};

} // namespace source
} // namespace maplite
