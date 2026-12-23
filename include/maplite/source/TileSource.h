#pragma once

#include "maplite/core/TileGrid.h"
#include "maplite/core/Types.h"
#include "maplite/source/TileCoord.h"

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>
#include <QVector>
#include <functional>

namespace maplite {
namespace source {

/** 矢量瓦片中的文字锚点（瓦片局部坐标，单位为 layer.extent）。 */
struct TileLabel {
    double x = 0.0;
    double y = 0.0;
    double extent = 4096.0;
    QString text;
    double fontSize = 13.0;
    int fontWeight = 500;
    QColor textColor = QColor(26, 36, 52);
    QColor haloColor = QColor(255, 255, 255, 245);
    double haloWidth = 1.5;
    int layerOrder = 0;
    double sortKey = 0.0;
    bool hasCustomStyle = false;
};

/**
 * 自定义瓦片加载回调：数据或错误二选一完成。
 * 允许同步或异步调用 callback，但重复调用只生效一次。
 */
using TileLoadCallback = std::function<void(const QByteArray& data, const QString& error)>;
using TileLoadFunction = std::function<void(const TileCoord& coord,
                                            const QString& url,
                                            TileLoadCallback callback)>;

/**
 * 通用瓦片数据源接口（对标 OpenLayers TileSource 的公共能力）。
 *
 * 约定：
 * - getTile() 同步返回内存/磁盘/占位结果，可在不阻塞的情况下触发异步请求；
 * - requestTile() 异步加载，并在完成时发出 tileReady/tileFailed；
 * - 所有异步瓦片加载共享统一的生命周期信号：
 *   loadStarted -> tileLoadStarted -> (tileLoadEnded + tileReady/tileFailed) -> loadEnded，
 *   并伴随 loadProgress(loaded, total)。
 * - 已命中内存缓存的 requestTile() 不再产生新的事件。
 */
class TileSource : public QObject {
    Q_OBJECT
public:
    explicit TileSource(QObject* parent = nullptr);
    ~TileSource() override = default;

    virtual QString projectionCode() const { return QStringLiteral("EPSG:3857"); }
    /** 可选自定义瓦片网格（512/度制/自定义分辨率）；空 resolutions 表示按投影默认网格。 */
    virtual TileGrid tileGrid() const { return TileGrid(); }
    virtual bool isVectorTileSource() const { return false; }
    virtual int tilePixelSize() const { return 256; }
    virtual bool screenSpaceLabelsEnabled() const { return false; }

    virtual QVector<TileLabel> labelsForTile(const TileCoord& coord) const
    {
        Q_UNUSED(coord);
        return {};
    }

    virtual QImage getTile(const TileCoord& coord) = 0;
    virtual QImage getMemoryCachedTile(const TileCoord& coord) const = 0;
    virtual void requestTile(const TileCoord& coord, double priority = 0.0) = 0;
    virtual void setFocusTile(int z, double centerTileX, double centerTileY) = 0;

    virtual void setPixelRatio(double ratio) { Q_UNUSED(ratio); }
    virtual double pixelRatio() const { return 1.0; }
    virtual void setLabelScale(double scale) { Q_UNUSED(scale); }
    virtual double labelScale() const { return 1.0; }

    /** 一次预取多个瓦片（按普通优先级规则请求，可随时被更高优先级打断）。 */
    virtual void preloadTiles(const QVector<TileCoord>& coords, double priority = 0.0);
    /** 取消排队中/在途请求并结束当前加载批次。子类可覆盖以中止网络请求。 */
    virtual void cancelPendingLoads();

    /** 设置自定义瓦片加载函数；设置后替换默认网络获取路径。 */
    void setTileLoadFunction(TileLoadFunction function);
    TileLoadFunction tileLoadFunction() const { return loadFunction_; }
    bool hasCustomTileLoadFunction() const { return static_cast<bool>(loadFunction_); }

    /** 所有瓦片请求附带的 HTTP 头（不记录到日志）。 */
    void setRequestHeaders(const QList<QPair<QByteArray, QByteArray>>& headers);
    QList<QPair<QByteArray, QByteArray>> requestHeaders() const { return requestHeaders_; }
    void setRequestTimeoutMs(int ms);
    int requestTimeoutMs() const { return requestTimeoutMs_; }

    bool isLoading() const { return !activeKeys_.isEmpty(); }
    int activeTileCount() const { return activeKeys_.size(); }
    int loadedTileCount() const { return completed_; }
    int totalTileCount() const { return total_; }
    /** 最近一次完成加载批次的总数/完成数（批次结束后保留）。 */
    int lastLoadedTileCount() const { return lastCompleted_; }
    int lastTotalTileCount() const { return lastTotal_; }

signals:
    void loadStarted();
    void loadProgress(int loaded, int total);
    void loadEnded();
    void tileLoadStarted(maplite::TileCoord coord);
    void tileLoadEnded(maplite::TileCoord coord);
    void tileReady(maplite::TileCoord coord, QImage image);
    void tileFailed(maplite::TileCoord coord, QString error);
    void offlineModeChanged(bool offline);
    void sourceChanged();
    void renderOptionsChanged();
    void tileRetryRequested();

protected:
    /** 标记一个瓦片请求进入加载批次（重复 key 会被忽略）。 */
    void notifyLoadQueued(const QString& key, const TileCoord& coord);
    /** 标记一个已排队的瓦片请求完成（成功或失败均调用，且只生效一次）。 */
    void notifyLoadCompleted(const QString& key, const TileCoord& coord);
    /** 标记排队请求被丢弃/取消（不计入完成数，修正 total）。 */
    void notifyLoadDropped(const QString& key);
    /** 清空加载批次跟踪（数据源切换时调用），必要时发出 loadEnded。 */
    void notifyLoadsCleared();

protected:
    TileLoadFunction loadFunction_;
    QList<QPair<QByteArray, QByteArray>> requestHeaders_;
    int requestTimeoutMs_ = 15000;

private:
    QSet<QString> activeKeys_;
    QHash<QString, TileCoord> activeCoords_;
    int total_ = 0;
    int completed_ = 0;
    int lastTotal_ = 0;
    int lastCompleted_ = 0;
};

} // namespace source
} // namespace maplite
