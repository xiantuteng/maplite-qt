#include "maplite/source/CanvasTileSource.h"

#include <algorithm>
#include <cmath>

namespace maplite {
namespace source {

CanvasTileSource::CanvasTileSource(QObject* parent)
    : TileSource(parent)
    , cache_(64)
{
}

void CanvasTileSource::setRenderFunction(RenderFunction fn)
{
    renderFn_ = std::move(fn);
    cache_.clear();
    emit tilesInvalidated();
    emit renderOptionsChanged();
}

void CanvasTileSource::setPixelRatio(double ratio)
{
    ratio = std::clamp(ratio, 1.0, 4.0);
    if (std::abs(ratio - pixelRatio_) < 1e-9) return;
    pixelRatio_ = ratio;
    cache_.clear();
    emit tilesInvalidated();
    emit renderOptionsChanged();
}

int CanvasTileSource::tilePixelSize() const
{
    return std::clamp(static_cast<int>(std::lround(256.0 * pixelRatio_)), 256, 1024);
}

void CanvasTileSource::setCacheCapacity(int tiles)
{
    cache_.setMaxCost(std::max(1, tiles));
}

QString CanvasTileSource::cacheKey(const TileCoord& coord) const
{
    return QStringLiteral("%1/%2/%3@%4").arg(coord.z).arg(coord.x).arg(coord.y).arg(tilePixelSize());
}

QImage CanvasTileSource::getMemoryCachedTile(const TileCoord& coord) const
{
    if (QImage* cached = cache_.object(cacheKey(coord))) return *cached;
    return QImage();
}

QImage CanvasTileSource::getTile(const TileCoord& coord)
{
    if (!renderFn_) return QImage();
    const QString key = cacheKey(coord);
    if (QImage* cached = cache_.object(key)) return *cached;
    QImage img = renderFn_(coord, tilePixelSize());
    if (img.isNull()) {
        img = QImage(tilePixelSize(), tilePixelSize(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
    }
    cache_.insert(key, new QImage(img));
    return img;
}

void CanvasTileSource::requestTile(const TileCoord& coord, double)
{
    if (!renderFn_) return;
    const QString key = cacheKey(coord);
    if (cache_.contains(key)) return;
    QImage img = getTile(coord);
    emit tileLoadStarted(coord);
    emit tileReady(coord, img);
    emit tileLoadEnded(coord);
    emit loadProgress(1, 1);
}

void CanvasTileSource::setFocusTile(int, double, double)
{
}

} // namespace source
} // namespace maplite
