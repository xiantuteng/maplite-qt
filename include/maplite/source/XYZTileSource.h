#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/source/MBTilesTileSource.h"
#include "maplite/source/ProceduralTileGenerator.h"
#include "maplite/source/TileSource.h"
#include "maplite/style/MapboxStyle.h"

#include <QCache>
#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>
#include <cstdint>
#include <memory>

namespace maplite {
namespace source {

enum class BaseMapPreset {
    OpenStreetMap = 0,
    EsriWorldImagery,
    ArcGISWorldStreet,
    OfflineGrid,
    MapLibreVector,
    CartoVoyager,
    OsmVector,
    MapTilerVector,
    MapTilerV4Vector
};

class XYZTileSource : public TileSource {
    Q_OBJECT
public:
    explicit XYZTileSource(QObject* parent = nullptr);

    void setUrlTemplate(const QString& urlTemplate);
    QString urlTemplate() const { return urlTemplate_; }
    /** 自定义瓦片 URL 构建函数（如 WMS/WMTS 参数化 URL，REQ-SRC-02）。 */
    void setTileUrlBuilder(std::function<QString(const maplite::TileCoord&)> builder);
    bool hasTileUrlBuilder() const { return static_cast<bool>(urlBuilder_); }

    /** Optional API key substituted into `{key}` placeholders in tile URLs (e.g., MapTiler). */
    void setApiKey(const QString& apiKey);
    QString apiKey() const { return apiKey_; }

    /** Optional Mapbox/MapLibre GL v8 style used to render vector tiles. */
    void setStyle(const std::shared_ptr<const style::MapboxStyle>& style);
    std::shared_ptr<const style::MapboxStyle> style() const { return style_; }
    bool setStyleJson(const QByteArray& json, QString* error = nullptr);
    void setStyleUrl(const QString& styleUrlTemplate);
    QString styleUrl() const { return styleUrlTemplate_; }

    void setPreset(BaseMapPreset preset);
    BaseMapPreset preset() const { return preset_; }

    void setOfflineMode(bool offline);
    bool offlineMode() const { return offlineMode_; }

    /**
     * 配置网络瓦片失败后的指数退避重试（毫秒）。
     * 默认 500ms 起始、30s 封顶；重试不设上限，避免临时性超时/限流导致瓦片永久缺失。
     */
    void setRetryBackoff(int initialDelayMs, int maxDelayMs);
    int retryInitialDelayMs() const { return retryInitialDelayMs_; }
    int retryMaxDelayMs() const { return retryMaxDelayMs_; }

    void setMemoryCacheCapacity(int tiles);
    void setDiskCacheEnabled(bool enabled);
    bool diskCacheEnabled() const { return diskCacheEnabled_; }

    /** Set custom directory where per-layer MBTiles cache files are stored. Empty uses default. */
    void setCacheDirectory(const QString& dir);
    QString cacheDirectory() const;
    /** Full path of the MBTiles cache file for the current layer/preset. */
    QString cacheFilePath() const;

    QString projectionCode() const override { return projectionCode_; }
    void setProjectionCode(const QString& code) { projectionCode_ = code; resetCacheForSourceChange(); }
    /** 自定义瓦片网格（如 512px、度制/自定义 origin/resolutions）。 */
    void setTileGrid(const TileGrid& grid);
    TileGrid tileGrid() const override { return customTileGrid_; }

    /**
     * 内容像素比（通常为 devicePixelRatio × 用户显示倍率）。
     * 用于 MVT / 占位瓦片的光栅化分辨率与 @2x 瓦片选择，范围 [1, 4]。
     */
    void setPixelRatio(double ratio) override;
    double pixelRatio() const override { return pixelRatio_; }

    /** 用户文字倍率（1.0/1.25/1.5/2.0），用于 MVT 与占位瓦片字号。 */
    void setLabelScale(double scale) override;
    double labelScale() const override { return labelScale_; }

    /** 是否允许对支持的服务（当前为 CARTO）请求 @2x 高分瓦片。 */
    void setHiDpiTilesEnabled(bool enabled);
    bool hiDpiTilesEnabled() const { return hiDpiTiles_; }
    bool usesHiDpiTiles() const;

    /** 当前瓦片实际光栅化尺寸（256 × pixelRatio，限制在 256..1024）。 */
    int tilePixelSize() const override;

    /**
     * 是否把 MVT 文字从瓦片位图中剥离，交由 MapRenderer 在屏幕空间绘制。
     * 开启后矢量瓦片不再烘焙文字，避免高分屏下文字发虚。
     */
    void setScreenSpaceLabelsEnabled(bool enabled);
    bool screenSpaceLabelsEnabled() const override { return screenSpaceLabelsEnabled_; }

    /** 已解析的 MVT 文字锚点；未加载或非矢量瓦片时返回空。 */
    QVector<TileLabel> labelsForTile(const TileCoord& coord) const override;

    bool isVectorTileSource() const override;

    /** Synchronously resolve a tile (memory/disk/procedural). May trigger network fetch. */
    QImage getTile(const TileCoord& coord) override;

    /** Return tile image only if already present in memory cache (never touches disk or network). */
    QImage getMemoryCachedTile(const TileCoord& coord) const override;

    /** Update the current viewport center tile used to prioritize pending requests. */
    void setFocusTile(int z, double centerTileX, double centerTileY) override;

    /** Request async load; emits tileReady when available. Lower priority loads first. */
    void requestTile(const TileCoord& coord, double priority = 0.0) override;

    /** 按范围与层级预加载瓦片（使用当前投影的瓦片网格）。 */
    void preloadExtent(const Extent& extent, int minZoom, int maxZoom, double priority = 0.0);
    /** 取消排队/在途请求（重试冷却记录保留策略由来源决定）。 */
    void cancelPendingLoads() override;

    static QString presetUrl(BaseMapPreset preset);

private slots:
    void onNetworkFinished();
    void processNextDiskTile();
    void processFallbackTiles();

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
    QImage loadFromDisk(const TileCoord& coord);
    void saveToDisk(const TileCoord& coord, const QByteArray& rawData) const;
    void saveToDisk(const TileCoord& coord, const QImage& image) const;
    void fetchNetwork(const TileCoord& coord);
    void completeTileLoad(const TileCoord& coord, const QString& key,
                          const QByteArray& rawData, const QString& networkError);
    void scheduleDiskLoad();
    void reprioritizePending();
    double computePriority(const TileCoord& coord) const;
    void drainPendingQueue();
    void resetCacheForSourceChange();
    QImage makeFallback(const TileCoord& coord) const;
    QString urlForCoord(const TileCoord& coord) const;
    void storeLabels(const TileCoord& coord, const format::MvtTile& tile);
    void dispatchVectorDecode(const TileCoord& coord, const QString& key,
                              const QByteArray& rawData, bool saveRawToDisk);
    void dispatchRasterDecode(const TileCoord& coord, const QString& key,
                              const QByteArray& rawData);
    QString styleCachePath(const QString& resolvedUrl) const;
    void cancelStyleFetch();
    void fetchStyleIfNeeded();
    void noteTileFailure(const QString& key);
    void scheduleRetryWake(qint64 delayMs);

    QString urlTemplate_;
    std::function<QString(const maplite::TileCoord&)> urlBuilder_;
    QString apiKey_;
    QString styleUrlTemplate_;
    QString loadedStyleUrl_;
    std::shared_ptr<const style::MapboxStyle> style_;
    uint64_t styleGeneration_ = 0;
    QPointer<QNetworkReply> styleReply_;
    BaseMapPreset preset_ = BaseMapPreset::OpenStreetMap;
    bool offlineMode_ = false;
    bool diskCacheEnabled_ = true;
    double pixelRatio_ = 1.0;
    double labelScale_ = 1.0;
    bool hiDpiTiles_ = true;
    bool screenSpaceLabelsEnabled_ = true;
    QString cacheDirectory_;
    mutable MBTilesTileSource mbtilesCache_;
    mutable QString openCachePath_;
    QString projectionCode_ = QStringLiteral("EPSG:3857");
    TileGrid customTileGrid_;
    QCache<QString, QImage> memoryCache_;
    QHash<QString, QVector<TileLabel>> tileLabels_;
    QNetworkAccessManager* nam_ = nullptr;
    QHash<QString, TileCoord> inflight_;
    QSet<QString> decoding_;
    QList<PendingRequest> pendingQueue_;
    QSet<QString> pendingKeys_;
    QList<PendingRequest> pendingDiskQueue_;
    QSet<QString> pendingDiskKeys_;
    bool diskTimerScheduled_ = false;
    QList<TileCoord> fallbackQueue_;
    QSet<QString> fallbackQueued_;
    QTimer* fallbackTimer_ = nullptr;
    int focusZ_ = -1;
    double focusTileX_ = 0.0;
    double focusTileY_ = 0.0;
    struct FailedRequest {
        int attempts = 0;
        qint64 nextRetryMs = 0;
    };
    QHash<QString, FailedRequest> failedRequests_;
    QElapsedTimer retryClock_;
    QTimer* retryTimer_ = nullptr;
    int retryInitialDelayMs_ = 500;
    int retryMaxDelayMs_ = 30000;
    uint64_t generation_ = 0;
    int maxConcurrent_ = 8;
};

} // namespace source
} // namespace maplite
