#include "maplite/source/ImageTileSource.h"

#include "maplite/core/Projection.h"
#include "maplite/core/TileGrid.h"

#include <algorithm>
#include <cmath>

namespace maplite {
namespace source {

ImageTileSource::ImageTileSource(QObject* parent)
    : TileSource(parent)
    , cache_(64)
{
}

void ImageTileSource::setImage(const QImage& image)
{
    image_ = image.isNull() ? QImage() : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    cache_.clear();
    emit renderOptionsChanged();
}

void ImageTileSource::setExtent(const Extent& extent)
{
    extent_ = extent;
    cache_.clear();
    emit renderOptionsChanged();
}

void ImageTileSource::setSourceProjection(const QString& code)
{
    const QString normalized = code.trimmed().toUpper();
    if (sourceProjection_ == normalized) {
        return;
    }
    sourceProjection_ = normalized.isEmpty() ? QStringLiteral("EPSG:3857") : normalized;
    cache_.clear();
    emit renderOptionsChanged();
}

void ImageTileSource::setCacheCapacity(int tiles)
{
    cache_.setMaxCost(std::max(1, tiles));
}

void ImageTileSource::setPixelRatio(double ratio)
{
    ratio = std::clamp(ratio, 1.0, 4.0);
    if (std::abs(ratio - pixelRatio_) < 1e-9) {
        return;
    }
    pixelRatio_ = ratio;
    cache_.clear();
    emit renderOptionsChanged();
}

int ImageTileSource::tilePixelSize() const
{
    return std::clamp(static_cast<int>(std::lround(256.0 * pixelRatio_)), 256, 1024);
}

void ImageTileSource::setFocusTile(int z, double centerTileX, double centerTileY)
{
    focusZ_ = z;
    focusX_ = centerTileX;
    focusY_ = centerTileY;
}

QString ImageTileSource::cacheKey(const TileCoord& coord) const
{
    return QStringLiteral("%1/%2/%3/%4")
        .arg(coord.z).arg(coord.x).arg(coord.y).arg(tilePixelSize());
}

QImage ImageTileSource::renderTile(const TileCoord& coord) const
{
    const int size = tilePixelSize();
    QImage out(size, size, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    if (!isValid()) {
        return out;
    }
    const TileGrid grid = tileGrid_.resolutions().isEmpty()
        ? TileGrid::createForProjection(QStringLiteral("EPSG:3857")) : tileGrid_;
    if (coord.z < 0 || coord.z > grid.maxZoom() || coord.x < 0 || coord.y < 0) {
        return out;
    }
    const Extent te = grid.tileExtent(coord);
    if (!te.isValid()) {
        return out;
    }
    const bool needTransform =
        sourceProjection_.compare(QStringLiteral("EPSG:3857"), Qt::CaseInsensitive) != 0;
    const int iw = image_.width();
    const int ih = image_.height();
    const double ew = extent_.width();
    const double eh = extent_.height();
    auto sample = [&](double u, double v) -> QRgb {
        // Bilinear sample with transparent outside.
        const double fx = u * iw - 0.5;
        const double fy = v * ih - 0.5;
        const int x0 = static_cast<int>(std::floor(fx));
        const int y0 = static_cast<int>(std::floor(fy));
        const double tx = fx - x0;
        const double ty = fy - y0;
        auto at = [&](int x, int y) -> QRgb {
            if (x < 0 || y < 0 || x >= iw || y >= ih) {
                return 0;
            }
            return image_.pixel(x, y);
        };
        const QRgb p00 = at(x0, y0);
        const QRgb p10 = at(x0 + 1, y0);
        const QRgb p01 = at(x0, y0 + 1);
        const QRgb p11 = at(x0 + 1, y0 + 1);
        auto mix = [&](int c00, int c10, int c01, int c11) {
            const double top = c00 + (c10 - c00) * tx;
            const double bottom = c01 + (c11 - c01) * tx;
            return static_cast<int>(std::lround(top + (bottom - top) * ty));
        };
        return qRgba(mix(qRed(p00), qRed(p10), qRed(p01), qRed(p11)),
                     mix(qGreen(p00), qGreen(p10), qGreen(p01), qGreen(p11)),
                     mix(qBlue(p00), qBlue(p10), qBlue(p01), qBlue(p11)),
                     mix(qAlpha(p00), qAlpha(p10), qAlpha(p01), qAlpha(p11)));
    };
    for (int py = 0; py < size; ++py) {
        const double wy = te.maxY - (static_cast<double>(py) + 0.5) / size * te.height();
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(py));
        for (int px = 0; px < size; ++px) {
            const double wx = te.minX + (static_cast<double>(px) + 0.5) / size * te.width();
            Coordinate sc(wx, wy);
            if (needTransform) {
                sc = proj::transform(sc, QStringLiteral("EPSG:3857"), sourceProjection_);
                if (!sc.isFinite()) {
                    continue;
                }
            }
            if (sc.x < extent_.minX || sc.x > extent_.maxX || sc.y < extent_.minY
                || sc.y > extent_.maxY) {
                continue;
            }
            const double u = (sc.x - extent_.minX) / ew;
            const double v = (extent_.maxY - sc.y) / eh;
            line[px] = sample(u, v);
        }
    }
    return out;
}

QImage ImageTileSource::getMemoryCachedTile(const TileCoord& coord) const
{
    if (QImage* cached = cache_.object(cacheKey(coord))) {
        return *cached;
    }
    return QImage();
}

QImage ImageTileSource::getTile(const TileCoord& coord)
{
    if (!isValid()) {
        return QImage();
    }
    const QString key = cacheKey(coord);
    if (QImage* cached = cache_.object(key)) {
        return *cached;
    }
    QImage img = renderTile(coord);
    cache_.insert(key, new QImage(img));
    return img;
}

void ImageTileSource::requestTile(const TileCoord& coord, double)
{
    if (!isValid()) {
        return;
    }
    const QString key = cacheKey(coord);
    if (cache_.contains(key)) {
        return;
    }
    QImage img = renderTile(coord);
    cache_.insert(key, new QImage(img));
    emit tileLoadStarted(coord);
    emit tileReady(coord, img);
    emit tileLoadEnded(coord);
    emit loadProgress(1, 1);
}

} // namespace source
} // namespace maplite
