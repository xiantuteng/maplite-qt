#pragma once

#include "maplite/core/Extent.h"
#include "maplite/source/TileSource.h"

#include <QCache>
#include <QImage>

namespace maplite {
namespace source {

/**
 * 静态/整幅影像瓦片源（REQ-RAS-01）。
 * 将一张已配准影像（像素 + 地理范围 + 源投影）按目标 EPSG:3857 瓦片网格重采样，
 * 可绑定到普通 TileLayer 参与图层栈、透明度、缩放范围与导出，并支持单幅影像重投影。
 */
class ImageTileSource : public TileSource {
    Q_OBJECT
public:
    explicit ImageTileSource(QObject* parent = nullptr);

    void setImage(const QImage& image);
    QImage image() const { return image_; }

    /** 影像在地理坐标（sourceProjection）中的范围。 */
    void setExtent(const Extent& extent);
    Extent extent() const { return extent_; }
    bool isValid() const { return !image_.isNull() && extent_.isValid() && !extent_.isEmpty(); }

    /** 影像源投影（如 EPSG:4326/EPSG:3857），输出瓦片始终为 EPSG:3857。 */
    void setSourceProjection(const QString& code);
    QString sourceProjection() const { return sourceProjection_; }

    /** 影像缩短缓存上限（瓦片数）。 */
    void setCacheCapacity(int tiles);

    QString projectionCode() const override { return QStringLiteral("EPSG:3857"); }
    void setTileGrid(const TileGrid& grid) { tileGrid_ = grid; cache_.clear(); emit renderOptionsChanged(); }
    TileGrid tileGrid() const override { return tileGrid_; }
    int tilePixelSize() const override;
    QImage getTile(const TileCoord& coord) override;
    QImage getMemoryCachedTile(const TileCoord& coord) const override;
    void requestTile(const TileCoord& coord, double priority = 0.0) override;
    void setFocusTile(int z, double centerTileX, double centerTileY) override;
    void setPixelRatio(double ratio) override;
    double pixelRatio() const override { return pixelRatio_; }

private:
    QString cacheKey(const TileCoord& coord) const;
    QImage renderTile(const TileCoord& coord) const;

    QImage image_;
    Extent extent_;
    QString sourceProjection_ = QStringLiteral("EPSG:3857");
    TileGrid tileGrid_;
    double pixelRatio_ = 1.0;
    mutable QCache<QString, QImage> cache_;
    int focusZ_ = -1;
    double focusX_ = 0.0;
    double focusY_ = 0.0;
};

} // namespace source
} // namespace maplite
