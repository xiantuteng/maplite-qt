#pragma once

#include "maplite/source/TileSource.h"

#include <QCache>
#include <QImage>
#include <functional>

namespace maplite {
namespace source {

/** 自定义 Canvas/回调瓦片源（REQ-LAYER-03）：每个瓦片由回调生成 QImage。 */
class CanvasTileSource : public TileSource {
    Q_OBJECT
public:
    using RenderFunction = std::function<QImage(const TileCoord& coord, int pixelSize)>;
    explicit CanvasTileSource(QObject* parent = nullptr);

    void setRenderFunction(RenderFunction fn);
    bool hasRenderFunction() const { return static_cast<bool>(renderFn_); }
    void setPixelRatio(double ratio) override;
    double pixelRatio() const override { return pixelRatio_; }
    int tilePixelSize() const override;
    void setCacheCapacity(int tiles);
    void setTileGrid(const TileGrid& grid) { tileGrid_ = grid; cache_.clear(); emit renderOptionsChanged(); }
    TileGrid tileGrid() const override { return tileGrid_; }
    void setProjectionCode(const QString& code) { projection_ = code; emit renderOptionsChanged(); }
    QString projectionCode() const override { return projection_; }

    QImage getTile(const TileCoord& coord) override;
    QImage getMemoryCachedTile(const TileCoord& coord) const override;
    void requestTile(const TileCoord& coord, double priority = 0.0) override;
    void setFocusTile(int z, double centerTileX, double centerTileY) override;

signals:
    void tilesInvalidated();

private:
    QString cacheKey(const TileCoord& coord) const;
    RenderFunction renderFn_;
    double pixelRatio_ = 1.0;
    mutable QCache<QString, QImage> cache_;
    TileGrid tileGrid_;
    QString projection_ = QStringLiteral("EPSG:3857");
};

} // namespace source
} // namespace maplite
