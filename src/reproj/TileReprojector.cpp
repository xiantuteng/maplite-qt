#include "qtopenlayers/reproj/TileReprojector.h"
#include "qtopenlayers/core/Projection.h"

#include <QtGlobal>
#include <algorithm>
#include <cmath>
#include <vector>

namespace ol {
namespace reproj {
namespace {

constexpr int kBaseGrid = 16; // 16x16 cells => 17x17 control points

struct SrcSample {
    double sx = 0.0;
    double sy = 0.0;
    bool ok = false;
};

QRgb lerpRgba(QRgb a, QRgb b, double t)
{
    const auto ch = [t](int ca, int cb) {
        return static_cast<int>(std::lround(ca + (cb - ca) * t));
    };
    return qRgba(ch(qRed(a), qRed(b)), ch(qGreen(a), qGreen(b)), ch(qBlue(a), qBlue(b)),
                 ch(qAlpha(a), qAlpha(b)));
}

} // namespace

ReprojectedTileCache::ReprojectedTileCache(int capacity)
    : cache_(std::max(1, capacity))
{
}

void ReprojectedTileCache::setCapacity(int capacity)
{
    cache_.setMaxCost(std::max(1, capacity));
}

void ReprojectedTileCache::clear()
{
    cache_.clear();
}

bool ReprojectedTileCache::contains(const ReprojectedTileCacheKey& key) const
{
    return cache_.contains(key);
}

QImage ReprojectedTileCache::get(const ReprojectedTileCacheKey& key) const
{
    if (QImage* img = cache_.object(key)) {
        return *img;
    }
    return {};
}

void ReprojectedTileCache::put(const ReprojectedTileCacheKey& key, const QImage& image)
{
    cache_.insert(key, new QImage(image));
}

TileReprojector::TileReprojector()
    : cache_(128)
{
}

Coordinate TileReprojector::dstPixelToSrcCoord(const ReprojectRequest& request, double px, double py)
{
    const Extent dstExtent = request.dstGrid.tileExtent(request.dstCoord);
    const double size = static_cast<double>(request.tileSize);
    const double dx = dstExtent.minX + (px + 0.5) / size * dstExtent.width();
    // Image row 0 is top (maxY)
    const double dy = dstExtent.maxY - (py + 0.5) / size * dstExtent.height();
    return proj::transform(Coordinate(dx, dy), request.dstProjection, request.srcProjection);
}

void TileReprojector::sourceCoverage(const ReprojectRequest& request,
                                      int& srcZ,
                                      int& minX,
                                      int& maxX,
                                      int& minY,
                                      int& maxY)
{
    const Extent dstExtent = request.dstGrid.tileExtent(request.dstCoord);
    const Extent srcExtent =
        proj::transformExtent(dstExtent, request.dstProjection, request.srcProjection);

    const double dstRes = request.dstGrid.resolution(request.dstCoord.z);
    // Approximate source resolution needed (world units in src space).
    const double srcWidth = std::max(srcExtent.width(), 1e-12);
    const double desiredSrcRes = srcWidth / static_cast<double>(request.tileSize);
    srcZ = request.srcGrid.zoomForResolution(desiredSrcRes);
    // Prefer slightly finer source when available.
    srcZ = std::min(srcZ + 1, request.srcGrid.maxZoom());
    srcZ = std::max(srcZ, request.srcGrid.minZoom());

    request.srcGrid.tileRangeForExtent(srcExtent, srcZ, minX, maxX, minY, maxY);
    // Clamp to sane bounds for that zoom (avoid wrapping explosion).
    const int maxIndex = (1 << srcZ) * 4 + 4;
    minX = std::max(minX, -maxIndex);
    maxX = std::min(maxX, maxIndex);
    minY = std::max(minY, -maxIndex);
    maxY = std::min(maxY, maxIndex);
}

QRgb TileReprojector::sampleBilinear(const QImage& img, double u, double v)
{
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
        return qRgba(0, 0, 0, 0);
    }
    if (u < 0.0 || v < 0.0 || u > 1.0 || v > 1.0) {
        return qRgba(0, 0, 0, 0);
    }

    const double x = u * (img.width() - 1);
    const double y = v * (img.height() - 1);
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, img.width() - 1);
    const int y1 = std::min(y0 + 1, img.height() - 1);
    const double fx = x - x0;
    const double fy = y - y0;

    const QImage src = (img.format() == QImage::Format_ARGB32 || img.format() == QImage::Format_RGB32)
        ? img
        : img.convertToFormat(QImage::Format_ARGB32);

    const QRgb c00 = src.pixel(x0, y0);
    const QRgb c10 = src.pixel(x1, y0);
    const QRgb c01 = src.pixel(x0, y1);
    const QRgb c11 = src.pixel(x1, y1);
    return lerpRgba(lerpRgba(c00, c10, fx), lerpRgba(c01, c11, fx), fy);
}

QImage TileReprojector::renderTile(const ReprojectRequest& request,
                                   const SourceTileProvider& provider) const
{
    const int size = request.tileSize;
    QImage out(size, size, QImage::Format_ARGB32);
    out.fill(qRgba(0, 0, 0, 0));

    if (request.srcProjection.compare(request.dstProjection, Qt::CaseInsensitive) == 0) {
        // Same projection: copy with optional parent fallback not handled here.
        QImage src = provider(request.dstCoord);
        if (!src.isNull()) {
            return src.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                .convertToFormat(QImage::Format_ARGB32);
        }
        return out;
    }

    int srcZ = 0, minX = 0, maxX = 0, minY = 0, maxY = 0;
    sourceCoverage(request, srcZ, minX, maxX, minY, maxY);

    QHash<TileCoord, QImage> srcTiles;
    for (int x = minX; x <= maxX; ++x) {
        for (int y = minY; y <= maxY; ++y) {
            const TileCoord c{srcZ, x, y};
            QImage img = provider(c);
            if (!img.isNull()) {
                if (img.format() != QImage::Format_ARGB32 && img.format() != QImage::Format_RGB32) {
                    img = img.convertToFormat(QImage::Format_ARGB32);
                }
                srcTiles.insert(c, img);
            }
        }
    }
    if (srcTiles.isEmpty()) {
        return out;
    }

    // Control grid in destination pixel space.
    const int cells = kBaseGrid;
    const int points = cells + 1;
    std::vector<SrcSample> grid(static_cast<size_t>(points * points));

    for (int j = 0; j < points; ++j) {
        for (int i = 0; i < points; ++i) {
            const double px = (static_cast<double>(i) / cells) * size - 0.5;
            const double py = (static_cast<double>(j) / cells) * size - 0.5;
            const Coordinate src = dstPixelToSrcCoord(request, px, py);
            SrcSample& s = grid[static_cast<size_t>(j * points + i)];
            s.sx = src.x;
            s.sy = src.y;
            s.ok = src.isFinite();
        }
    }

    auto sampleSrc = [&](double sx, double sy) -> QRgb {
        const TileCoord tc = request.srcGrid.tileCoordForCoord(sx, sy, srcZ);
        const auto it = srcTiles.constFind(tc);
        if (it == srcTiles.cend()) {
            return qRgba(0, 0, 0, 0);
        }
        const Extent te = request.srcGrid.tileExtent(tc);
        if (!te.isValid() || te.width() <= 0 || te.height() <= 0) {
            return qRgba(0, 0, 0, 0);
        }
        const double u = (sx - te.minX) / te.width();
        const double v = (te.maxY - sy) / te.height();
        return sampleBilinear(*it, u, v);
    };

    // Fill destination pixels by bilinear interpolation of control grid corners.
    for (int cellY = 0; cellY < cells; ++cellY) {
        for (int cellX = 0; cellX < cells; ++cellX) {
            const SrcSample& s00 = grid[static_cast<size_t>(cellY * points + cellX)];
            const SrcSample& s10 = grid[static_cast<size_t>(cellY * points + cellX + 1)];
            const SrcSample& s01 = grid[static_cast<size_t>((cellY + 1) * points + cellX)];
            const SrcSample& s11 = grid[static_cast<size_t>((cellY + 1) * points + cellX + 1)];
            if (!(s00.ok && s10.ok && s01.ok && s11.ok)) {
                continue;
            }

            const int x0 = static_cast<int>(std::lround((static_cast<double>(cellX) / cells) * size));
            const int x1 = static_cast<int>(std::lround((static_cast<double>(cellX + 1) / cells) * size));
            const int y0 = static_cast<int>(std::lround((static_cast<double>(cellY) / cells) * size));
            const int y1 = static_cast<int>(std::lround((static_cast<double>(cellY + 1) / cells) * size));

            for (int py = y0; py < y1; ++py) {
                const double ty = (y1 == y0) ? 0.0
                                             : (static_cast<double>(py - y0) / static_cast<double>(y1 - y0));
                for (int px = x0; px < x1; ++px) {
                    const double tx = (x1 == x0) ? 0.0
                                                 : (static_cast<double>(px - x0) / static_cast<double>(x1 - x0));
                    const double sx = s00.sx * (1 - tx) * (1 - ty) + s10.sx * tx * (1 - ty)
                        + s01.sx * (1 - tx) * ty + s11.sx * tx * ty;
                    const double sy = s00.sy * (1 - tx) * (1 - ty) + s10.sy * tx * (1 - ty)
                        + s01.sy * (1 - tx) * ty + s11.sy * tx * ty;
                    out.setPixel(px, py, sampleSrc(sx, sy));
                }
            }
        }
    }

    return out;
}

QImage TileReprojector::reproject(const ReprojectRequest& request, const SourceTileProvider& provider)
{
    ReprojectedTileCacheKey key;
    key.srcProjection = request.srcProjection.toUpper();
    key.dstProjection = request.dstProjection.toUpper();
    key.z = request.dstCoord.z;
    key.x = request.dstCoord.x;
    key.y = request.dstCoord.y;

    if (cache_.contains(key)) {
        return cache_.get(key);
    }

    QImage image = renderTile(request, provider);
    cache_.put(key, image);
    return image;
}

} // namespace reproj
} // namespace ol
