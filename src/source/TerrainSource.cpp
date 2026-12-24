#include "maplite/source/TerrainSource.h"

#include "maplite/core/Projection.h"
#include "maplite/core/TileGrid.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QStandardPaths>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

#if defined(MLQT_HAVE_GDAL) && MLQT_HAVE_GDAL
#  include <gdal_priv.h>
#  include <ogr_spatialref.h>
#endif

namespace maplite {
namespace source {
namespace {

float bilinear(float v00, float v10, float v01, float v11, float tx, float ty)
{
    const float a = v00 * (1.f - tx) + v10 * tx;
    const float b = v01 * (1.f - tx) + v11 * tx;
    return a * (1.f - ty) + b * ty;
}

} // namespace

bool AsciiGridTerrainSource::load(const QString& filePath)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    return loadFromString(QString::fromUtf8(f.readAll()));
}

bool AsciiGridTerrainSource::loadFromString(const QString& ascii)
{
    return parse(ascii);
}

bool AsciiGridTerrainSource::parse(const QString& text)
{
    valid_ = false;
    data_.clear();
    QStringList lines = text.split(QLatin1Char('\n'),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                                   Qt::SkipEmptyParts
#else
                                   QString::SkipEmptyParts
#endif
    );
    for (QString& line : lines) {
        line = line.trimmed();
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }
    }

    auto splitWs = [](const QString& line) {
        return line.split(QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                          Qt::SkipEmptyParts
#else
                          QString::SkipEmptyParts
#endif
        );
    };

    auto takeHeader = [&](const QString& key, QString& value) -> bool {
        for (int i = 0; i < lines.size(); ++i) {
            const QString line = lines[i].trimmed();
            if (line.startsWith(key, Qt::CaseInsensitive)) {
                // Allow tabs by normalizing.
                const QString normalized = QString(line).replace(QLatin1Char('\t'), QLatin1Char(' '));
                const QStringList parts = splitWs(normalized);
                if (parts.size() >= 2) {
                    value = parts[1];
                    lines.removeAt(i);
                    return true;
                }
            }
        }
        return false;
    };

    QString v;
    if (!takeHeader(QStringLiteral("NCOLS"), v)) {
        return false;
    }
    ncols_ = v.toInt();
    if (!takeHeader(QStringLiteral("NROWS"), v)) {
        return false;
    }
    nrows_ = v.toInt();

    corner_ = true;
    if (takeHeader(QStringLiteral("XLLCORNER"), v)) {
        xll_ = v.toDouble();
    } else if (takeHeader(QStringLiteral("XLLCENTER"), v)) {
        xll_ = v.toDouble();
        corner_ = false;
    } else {
        return false;
    }
    if (takeHeader(QStringLiteral("YLLCORNER"), v)) {
        yll_ = v.toDouble();
        corner_ = true;
    } else if (takeHeader(QStringLiteral("YLLCENTER"), v)) {
        yll_ = v.toDouble();
        corner_ = false;
    } else {
        return false;
    }
    if (!takeHeader(QStringLiteral("CELLSIZE"), v)) {
        return false;
    }
    cellsize_ = v.toDouble();
    if (takeHeader(QStringLiteral("NODATA_VALUE"), v)) {
        nodata_ = v.toFloat();
    }

    data_.reserve(ncols_ * nrows_);
    for (const QString& line : lines) {
        const QString normalized = QString(line).replace(QLatin1Char('\t'), QLatin1Char(' '));
        const QStringList vals = splitWs(normalized);
        for (const QString& s : vals) {
            data_.push_back(s.toFloat());
        }
    }
    if (static_cast<int>(data_.size()) < ncols_ * nrows_) {
        return false;
    }

    const double half = corner_ ? 0.0 : cellsize_ * 0.5;
    const double minX = xll_ - (corner_ ? 0.0 : half);
    const double minY = yll_ - (corner_ ? 0.0 : half);
    extent_ = Extent(minX, minY, minX + ncols_ * cellsize_, minY + nrows_ * cellsize_);

    minElev_ = std::numeric_limits<float>::max();
    maxElev_ = std::numeric_limits<float>::lowest();
    for (float e : data_) {
        if (e == nodata_) {
            continue;
        }
        minElev_ = std::min(minElev_, e);
        maxElev_ = std::max(maxElev_, e);
    }
    if (minElev_ > maxElev_) {
        minElev_ = maxElev_ = 0.f;
    }

    valid_ = true;
    ++revision_;
    return true;
}

bool AsciiGridTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    outElev = 0.f;
    if (!valid_ || !extent_.contains(lonDeg, latDeg)) {
        return false;
    }
    const double half = corner_ ? 0.0 : cellsize_ * 0.5;
    const double originX = xll_ - (corner_ ? 0.0 : half);
    const double originY = yll_ - (corner_ ? 0.0 : half);
    const double fx = (lonDeg - originX) / cellsize_;
    const double fy = (latDeg - originY) / cellsize_; // 0 at south edge, nrows at north edge
    // ASC rows are top-to-bottom; row 0 is northernmost.
    const double rowF = static_cast<double>(nrows_) - fy;
    const double colF = fx;

    if (colF < 0 || rowF < 0 || colF > ncols_ - 1 || rowF > nrows_ - 1) {
        return false;
    }

    const int c0 = static_cast<int>(std::floor(colF));
    const int r0 = static_cast<int>(std::floor(rowF));
    const int c1 = std::min(c0 + 1, ncols_ - 1);
    const int r1 = std::min(r0 + 1, nrows_ - 1);
    const float tx = static_cast<float>(colF - c0);
    const float ty = static_cast<float>(rowF - r0);

    const auto at = [&](int r, int c) {
        return data_[static_cast<size_t>(r * ncols_ + c)];
    };
    const float v00 = at(r0, c0);
    const float v10 = at(r0, c1);
    const float v01 = at(r1, c0);
    const float v11 = at(r1, c1);
    if (v00 == nodata_ || v10 == nodata_ || v01 == nodata_ || v11 == nodata_) {
        return false;
    }
    outElev = bilinear(v00, v10, v01, v11, tx, ty);
    return true;
}

bool HeightmapTerrainSource::load(const QImage& image,
                                  const Extent& extentWgs84,
                                  Encoding encoding,
                                  float minElev,
                                  float maxElev)
{
    if (image.isNull() || !extentWgs84.isValid()) {
        return false;
    }
    image_ = image.convertToFormat(QImage::Format_ARGB32);
    extent_ = extentWgs84;
    encoding_ = encoding;
    minElev_ = minElev;
    maxElev_ = maxElev;
    if (encoding_ == Encoding::Terrarium) {
        minElev_ = -32768.f;
        maxElev_ = 32767.f;
    }
    valid_ = true;
    ++revision_;
    return true;
}

float HeightmapTerrainSource::decodePixel(const QRgb pixel) const
{
    if (encoding_ == Encoding::Terrarium) {
        const int r = qRed(pixel);
        const int g = qGreen(pixel);
        const int b = qBlue(pixel);
        return static_cast<float>(r * 256 + g + b / 256.0 - 32768.0);
    }
    const float t = qRed(pixel) / 255.f;
    return minElev_ + t * (maxElev_ - minElev_);
}

bool HeightmapTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    outElev = 0.f;
    if (!valid_ || !extent_.contains(lonDeg, latDeg)) {
        return false;
    }
    const double u = (lonDeg - extent_.minX) / extent_.width();
    const double v = 1.0 - (latDeg - extent_.minY) / extent_.height();
    const double x = u * (image_.width() - 1);
    const double y = v * (image_.height() - 1);
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, image_.width() - 1);
    const int y1 = std::min(y0 + 1, image_.height() - 1);
    const float tx = static_cast<float>(x - x0);
    const float ty = static_cast<float>(y - y0);
    const float v00 = decodePixel(image_.pixel(x0, y0));
    const float v10 = decodePixel(image_.pixel(x1, y0));
    const float v01 = decodePixel(image_.pixel(x0, y1));
    const float v11 = decodePixel(image_.pixel(x1, y1));
    outElev = bilinear(v00, v10, v01, v11, tx, ty);
    return true;
}

ProceduralTerrainSource::ProceduralTerrainSource(float amplitude)
    : amplitude_(amplitude)
{
}

bool ProceduralTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    // Simple multi-frequency ridges.
    const double a = std::sin(lonDeg * 0.15) * std::cos(latDeg * 0.2);
    const double b = std::sin(lonDeg * 0.6 + latDeg * 0.4) * 0.35;
    const double c = std::sin((lonDeg + latDeg) * 1.3) * 0.15;
    outElev = static_cast<float>((a + b + c) * amplitude_);
    return true;
}

bool TerrainSource::sampleTileGrid(const TileCoord& coord, int n, float* outElev, quint8* outValid) const
{
    if (!outElev || n <= 0) {
        return false;
    }
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const Extent te = grid.tileExtent(coord);
    const double denom = (n > 1) ? static_cast<double>(n - 1) : 1.0;
    bool any = false;
    for (int iy = 0; iy < n; ++iy) {
        const double ty = static_cast<double>(iy) / denom;
        const double yMerc = te.maxY + (te.minY - te.maxY) * ty;
        for (int ix = 0; ix < n; ++ix) {
            const double tx = static_cast<double>(ix) / denom;
            const double xMerc = te.minX + (te.maxX - te.minX) * tx;
            const Coordinate ll = proj::toLonLat(Coordinate(xMerc, yMerc));
            const int idx = iy * n + ix;
            float e = 0.f;
            const bool ok = ll.isFinite() && sampleElevation(ll.x, ll.y, e);
            outElev[idx] = ok ? e : 0.f;
            if (outValid) {
                outValid[idx] = ok ? 1 : 0;
            }
            any = any || ok;
        }
    }
    return any;
}

bool TerrainSource::sampleTileGridWithMargin(const TileCoord& coord, int n, double margin,
                                             float* outElev, quint8* outValid) const
{
    if (!outElev || n <= 0) {
        return false;
    }
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const Extent te = grid.tileExtent(coord);
    const double denom = (n > 1) ? static_cast<double>(n - 1) : 1.0;
    const double span = 1.0 + 2.0 * margin;
    bool any = false;
    for (int iy = 0; iy < n; ++iy) {
        const double ty = -margin + span * static_cast<double>(iy) / denom;
        const double yMerc = te.maxY + (te.minY - te.maxY) * ty;
        for (int ix = 0; ix < n; ++ix) {
            const double tx = -margin + span * static_cast<double>(ix) / denom;
            const double xMerc = te.minX + (te.maxX - te.minX) * tx;
            const Coordinate ll = proj::toLonLat(Coordinate(xMerc, yMerc));
            const int idx = iy * n + ix;
            float e = 0.f;
            const bool ok = ll.isFinite() && sampleElevation(ll.x, ll.y, e);
            outElev[idx] = ok ? e : 0.f;
            if (outValid) {
                outValid[idx] = ok ? 1 : 0;
            }
            any = any || ok;
        }
    }
    return any;
}

namespace {

inline float decodeTerrariumPixel(QRgb pixel)
{
    const int r = qRed(pixel);
    const int g = qGreen(pixel);
    const int b = qBlue(pixel);
    return static_cast<float>(r * 256.0 + g + b / 256.0 - 32768.0);
}

inline QRgb pixelAt(const QImage& img, int x, int y)
{
    const auto* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
    return row[x];
}

void lonLatToGlobalTile(double lonDeg, double latDeg, int z, double& gx, double& gy)
{
    const int count = 1 << z;
    const double n = static_cast<double>(count);
    const double latClamped = std::clamp(latDeg, -85.05112878, 85.05112878);
    const double latRad = qDegreesToRadians(latClamped);
    double lonWrapped = std::fmod(lonDeg + 180.0, 360.0);
    if (lonWrapped < 0.0) {
        lonWrapped += 360.0;
    }
    gx = (lonWrapped / 360.0) * n;
    gy = (1.0 - std::log(std::tan(latRad) + 1.0 / std::cos(latRad)) / M_PI) * 0.5 * n;
    // Longitude wraps: x == 2^z is the same meridian as x == 0.
    if (gx >= n) {
        gx = std::fmod(gx, n);
    }
    gx = std::clamp(gx, 0.0, std::nextafter(n, 0.0));
    gy = std::clamp(gy, 0.0, n);
}

void wrapLongitudeTileCoord(double& g, int count)
{
    const double n = static_cast<double>(count);
    if (g >= n || g < 0.0) {
        g = std::fmod(g, n);
        if (g < 0.0) {
            g += n;
        }
    }
    if (g >= n) {
        g = 0.0;
    }
}

void splitTileCoord(double g, int count, int& tile, double& frac, bool wrapX)
{
    if (wrapX) {
        wrapLongitudeTileCoord(g, count);
    }
    tile = static_cast<int>(std::floor(g));
    if (tile >= count) {
        tile = count - 1;
        frac = 1.0;
        return;
    }
    if (tile < 0) {
        tile = 0;
        frac = 0.0;
        return;
    }
    frac = std::clamp(g - static_cast<double>(tile), 0.0, 1.0);
}

uint64_t mixRevision(uint64_t seed, uint64_t value)
{
    seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
    return seed;
}

} // namespace

QString OnlineTerrainSource::defaultTerrariumUrl()
{
    return QStringLiteral("https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png");
}

OnlineTerrainSource::OnlineTerrainSource(QObject* parent)
    : QObject(parent)
    , urlTemplate_(defaultTerrariumUrl())
    , memoryCache_(256)
{
    nam_ = new QNetworkAccessManager(this);
}

void OnlineTerrainSource::bumpLocalEpoch()
{
    ++localEpoch_;
    ++revision_;
}

quint64 OnlineTerrainSource::tileKey(int z, int x, int y)
{
    return (static_cast<quint64>(z) & 0xFFULL) << 56
        | (static_cast<quint64>(static_cast<quint32>(x)) & 0x0FFFFFFFULL) << 28
        | (static_cast<quint64>(static_cast<quint32>(y)) & 0x0FFFFFFFULL);
}

quint64 OnlineTerrainSource::tileKey(const TileCoord& coord)
{
    return tileKey(coord.z, coord.x, coord.y);
}

TileCoord OnlineTerrainSource::clampCoord(const TileCoord& coord) const
{
    TileCoord tc = coord;
    if (tc.z < 0) {
        tc.z = 0;
    }
    if (tc.z > maxZoom_) {
        const int shift = tc.z - maxZoom_;
        tc.z = maxZoom_;
        tc.x >>= shift;
        tc.y >>= shift;
    }
    const int count = 1 << tc.z;
    tc.x = ((tc.x % count) + count) % count;
    tc.y = std::clamp(tc.y, 0, count - 1);
    return tc;
}

TileCoord OnlineTerrainSource::spatialCoord(const TileCoord& coord) const
{
    TileCoord tc = coord;
    if (tc.z < 0) {
        tc.z = 0;
    }
    // Keep the rendered tile's spatial zoom even when it exceeds maxZoom_.
    // Clamp only to a safe shift width so 1 << z is well-defined.
    if (tc.z > 30) {
        tc.z = 30;
    }
    const int count = 1 << tc.z;
    tc.x = ((tc.x % count) + count) % count;
    tc.y = std::clamp(tc.y, 0, count - 1);
    return tc;
}

int OnlineTerrainSource::elevationQueryZoom() const
{
    return std::clamp(activeZoom_, 0, maxZoom_);
}

TileCoord OnlineTerrainSource::elevationQueryTile(const TileCoord& coord) const
{
    TileCoord tc = spatialCoord(coord);
    const int zQuery = elevationQueryZoom();
    if (tc.z > zQuery) {
        const int shift = tc.z - zQuery;
        tc.z = zQuery;
        tc.x >>= shift;
        tc.y >>= shift;
    }
    return tc;
}

void OnlineTerrainSource::setUrlTemplate(const QString& urlTemplate)
{
    const QString trimmed = urlTemplate.trimmed();
    if (trimmed.isEmpty() || trimmed == urlTemplate_) {
        return;
    }
    urlTemplate_ = trimmed;
    ++generation_;
    memoryCache_.clear();
    inflight_.clear();
    pendingQueue_.clear();
    pendingKeys_.clear();
    failedKeys_.clear();
    closeCache();
    bumpLocalEpoch();
}

void OnlineTerrainSource::setEnabled(bool enabled)
{
    if (enabled_ == enabled) {
        return;
    }
    enabled_ = enabled;
    bumpLocalEpoch();
}

void OnlineTerrainSource::setOfflineMode(bool offline)
{
    offlineMode_ = offline;
    if (offline) {
        pendingQueue_.clear();
        pendingKeys_.clear();
    }
}

void OnlineTerrainSource::setMaxZoom(int maxZoom)
{
    maxZoom_ = std::clamp(maxZoom, 0, 15);
    activeZoom_ = std::clamp(activeZoom_, 0, maxZoom_);
}

void OnlineTerrainSource::setActiveZoom(int z)
{
    const int clamped = std::clamp(z, 0, maxZoom_);
    if (activeZoom_ == clamped) {
        return;
    }
    activeZoom_ = clamped;
    // Drop queued requests from stale zoom levels; in-flight requests may still
    // finish and populate warm caches, but new prefetches should focus on the
    // current zoom to avoid request storms while zooming.
    pendingQueue_.clear();
    pendingKeys_.clear();
}

void OnlineTerrainSource::setMemoryCacheCapacity(int tiles)
{
    memoryCache_.setMaxCost(std::max(16, tiles));
}

void OnlineTerrainSource::setDiskCacheEnabled(bool enabled)
{
    if (diskCacheEnabled_ == enabled) {
        return;
    }
    diskCacheEnabled_ = enabled;
    if (!diskCacheEnabled_) {
        closeCache();
    }
}

void OnlineTerrainSource::setCacheDirectory(const QString& dir)
{
    const QString cleaned = dir.trimmed();
    if (cleaned == cacheDirectory_) {
        return;
    }
    cacheDirectory_ = cleaned;
    closeCache();
}

QString OnlineTerrainSource::cacheDirectory() const
{
    if (!cacheDirectory_.isEmpty()) {
        return cacheDirectory_;
    }
    const QString base = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    return base + QStringLiteral("/terrain");
}

QString OnlineTerrainSource::cacheFilePath() const
{
    const QByteArray hash = QCryptographicHash::hash(urlTemplate_.toUtf8(), QCryptographicHash::Sha1)
                                .toHex()
                                .left(12);
    return cacheDirectory() + QStringLiteral("/terrarium_%1.mbtiles").arg(QString::fromLatin1(hash));
}

QString OnlineTerrainSource::urlForCoord(const TileCoord& coord) const
{
    QString url = urlTemplate_;
    url.replace(QStringLiteral("{z}"), QString::number(coord.z));
    url.replace(QStringLiteral("{x}"), QString::number(coord.x));
    url.replace(QStringLiteral("{y}"), QString::number(coord.y));
    return url;
}

bool OnlineTerrainSource::ensureCacheOpen() const
{
    if (!diskCacheEnabled_) {
        return false;
    }
    const QString path = cacheFilePath();
    if (mbtilesCache_.isOpen() && openCachePath_ == path) {
        return true;
    }
    closeCache();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QVariantMap meta;
    meta.insert(QStringLiteral("name"), QStringLiteral("MapLiteQt Online Terrain"));
    meta.insert(QStringLiteral("format"), QStringLiteral("png"));
    meta.insert(QStringLiteral("minzoom"), 0);
    meta.insert(QStringLiteral("maxzoom"), maxZoom_);
    if (!mbtilesCache_.openForWrite(path, meta)) {
        return false;
    }
    openCachePath_ = path;
    return true;
}

void OnlineTerrainSource::closeCache() const
{
    if (mbtilesCache_.isOpen()) {
        mbtilesCache_.close();
    }
    openCachePath_.clear();
}

void OnlineTerrainSource::prefetchTile(const TileCoord& coord) const
{
    if (!enabled_) {
        return;
    }
    const_cast<OnlineTerrainSource*>(this)->requestTile(coord);
}

void OnlineTerrainSource::storeDecodedTile(const TileCoord& coord, const QImage& img)
{
    const quint64 key = tileKey(coord);
    auto* entry = new CachedTerrainTile;
    entry->image = img.convertToFormat(QImage::Format_ARGB32);
    entry->version = ++versionClock_;
    memoryCache_.insert(key, entry);
    ++revision_;
}

void OnlineTerrainSource::requestTile(const TileCoord& coord)
{
    if (!enabled_ || coord.z < 0) {
        return;
    }
    TileCoord tc = coord;
    if (tc.z > maxZoom_) {
        const int shift = tc.z - maxZoom_;
        tc.z = maxZoom_;
        tc.x >>= shift;
        tc.y >>= shift;
    }
    const int count = 1 << tc.z;
    tc.x = ((tc.x % count) + count) % count;
    if (tc.y < 0 || tc.y >= count) {
        return;
    }

    const quint64 key = tileKey(tc);
    if (memoryCache_.contains(key)) {
        return;
    }
    if (inflight_.contains(key) || pendingKeys_.contains(key) || failedKeys_.contains(key)) {
        return;
    }

    if (ensureCacheOpen() && mbtilesCache_.hasTile(tc)) {
        QImage img = mbtilesCache_.getRasterTile(tc);
        if (!img.isNull()) {
            storeDecodedTile(tc, img);
            emit tileReady(tc);
            return;
        }
    }

    if (offlineMode_) {
        return;
    }

    // Cap the pending queue: tiles are requested in screen-priority order, so
    // ignoring farther tiles beyond the cap prevents long backlogs during zooms.
    constexpr int kMaxPending = 32;
    if (pendingQueue_.size() >= kMaxPending) {
        return;
    }
    pendingKeys_.insert(key);
    pendingQueue_.append(tc);
    drainPendingQueue();
}

void OnlineTerrainSource::drainPendingQueue()
{
    while (inflight_.size() < maxConcurrent_ && !pendingQueue_.isEmpty()) {
        const TileCoord tc = pendingQueue_.takeFirst();
        const quint64 key = tileKey(tc);
        pendingKeys_.remove(key);
        if (memoryCache_.contains(key) || inflight_.contains(key)) {
            continue;
        }
        fetchNetwork(tc);
    }
}

void OnlineTerrainSource::fetchNetwork(const TileCoord& coord)
{
    const quint64 key = tileKey(coord);
    const QUrl url(urlForCoord(coord));
    if (!url.isValid()) {
        failedKeys_.insert(key);
        return;
    }
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "MapLiteQt/0.1 (online terrain)");
    req.setAttribute(QNetworkRequest::HttpPipeliningAllowedAttribute, true);
    QNetworkReply* reply = nam_->get(req);
    reply->setProperty("mlqt_z", coord.z);
    reply->setProperty("mlqt_x", coord.x);
    reply->setProperty("mlqt_y", coord.y);
    reply->setProperty("mlqt_gen", QVariant::fromValue<qulonglong>(generation_));
    inflight_.insert(key, coord);
    connect(reply, &QNetworkReply::finished, this, &OnlineTerrainSource::onNetworkFinished);
}

void OnlineTerrainSource::onNetworkFinished()
{
    auto* reply = qobject_cast<QNetworkReply*>(sender());
    if (!reply) {
        return;
    }
    reply->deleteLater();

    const TileCoord tc{
        reply->property("mlqt_z").toInt(),
        reply->property("mlqt_x").toInt(),
        reply->property("mlqt_y").toInt()
    };
    const quint64 key = tileKey(tc);
    const uint64_t replyGen = reply->property("mlqt_gen").toULongLong();

    if (replyGen != generation_) {
        inflight_.remove(key);
        drainPendingQueue();
        return;
    }

    if (reply->error() != QNetworkReply::NoError) {
        inflight_.remove(key);
        failedKeys_.insert(key);
        emit tileFailed(tc, reply->errorString());
        drainPendingQueue();
        return;
    }

    const QByteArray data = reply->readAll();
    const uint64_t gen = generation_;
    QPointer<OnlineTerrainSource> self(this);
    // PNG 解码放到线程池，避免多块地形同时返回时在 UI 线程连续解压卡顿。
    QThreadPool::globalInstance()->start([self, tc, key, data, gen]() {
        const QImage img = QImage::fromData(data, "PNG");
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            self.data(),
            [self, tc, key, data, gen, img]() {
                if (!self || self->generation_ != gen) {
                    return;
                }
                self->inflight_.remove(key);
                if (img.isNull()) {
                    self->failedKeys_.insert(key);
                    emit self->tileFailed(tc, QStringLiteral("Invalid terrain PNG data"));
                    self->drainPendingQueue();
                    return;
                }
                self->storeDecodedTile(tc, img);
                if (self->ensureCacheOpen()) {
                    self->mbtilesCache_.putRawTile(tc, data);
                }
                emit self->tileReady(tc);
                self->drainPendingQueue();
            },
            Qt::QueuedConnection);
    });
}

const OnlineTerrainSource::CachedTerrainTile* OnlineTerrainSource::cachedTile(int z, int x, int y) const
{
    return memoryCache_.object(tileKey(z, x, y));
}

const QImage* OnlineTerrainSource::cachedImage(int z, int x, int y) const
{
    if (const CachedTerrainTile* tile = cachedTile(z, x, y)) {
        return &tile->image;
    }
    return nullptr;
}

bool OnlineTerrainSource::sampleFromImage(const QImage& img, double fx, double fy, float& outElev) const
{
    if (img.isNull() || img.width() <= 0 || img.height() <= 0) {
        return false;
    }
    const QImage* src = &img;
    QImage converted;
    if (img.format() != QImage::Format_ARGB32 && img.format() != QImage::Format_RGB32) {
        converted = img.convertToFormat(QImage::Format_ARGB32);
        src = &converted;
    }
    const double x = fx * (src->width() - 1);
    const double y = fy * (src->height() - 1);
    const int x0 = std::clamp(static_cast<int>(std::floor(x)), 0, src->width() - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor(y)), 0, src->height() - 1);
    const int x1 = std::min(x0 + 1, src->width() - 1);
    const int y1 = std::min(y0 + 1, src->height() - 1);
    const float tx = static_cast<float>(x - x0);
    const float ty = static_cast<float>(y - y0);
    const float v00 = decodeTerrariumPixel(pixelAt(*src, x0, y0));
    const float v10 = decodeTerrariumPixel(pixelAt(*src, x1, y0));
    const float v01 = decodeTerrariumPixel(pixelAt(*src, x0, y1));
    const float v11 = decodeTerrariumPixel(pixelAt(*src, x1, y1));
    outElev = bilinear(v00, v10, v01, v11, tx, ty);
    return true;
}

bool OnlineTerrainSource::globalTileCoordsFromLonLat(double lonDeg, double latDeg, int z,
                                                     double& gx, double& gy) const
{
    lonLatToGlobalTile(lonDeg, latDeg, z, gx, gy);
    return true;
}

bool OnlineTerrainSource::sampleAtTileCoords(double gx, double gy, int z, float& outElev) const
{
    double x = gx;
    double y = gy;
    for (int zz = std::clamp(z, 0, maxZoom_); zz >= 0; --zz, x *= 0.5, y *= 0.5) {
        const int count = 1 << zz;
        int tileX = 0;
        int tileY = 0;
        double fx = 0.0;
        double fy = 0.0;
        splitTileCoord(x, count, tileX, fx, true);
        splitTileCoord(y, count, tileY, fy, false);
        if (const QImage* img = cachedImage(zz, tileX, tileY)) {
            return sampleFromImage(*img, fx, fy, outElev);
        }
    }
    return false;
}

bool OnlineTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    outElev = 0.f;
    if (!enabled_) {
        return false;
    }
    const int z = std::clamp(activeZoom_, 0, maxZoom_);
    double gx = 0.0;
    double gy = 0.0;
    globalTileCoordsFromLonLat(lonDeg, latDeg, z, gx, gy);
    return sampleAtTileCoords(gx, gy, z, outElev);
}

bool OnlineTerrainSource::hasElevationForTile(const TileCoord& coord) const
{
    if (!enabled_ || coord.z < 0) {
        return false;
    }
    const TileCoord tc = elevationQueryTile(coord);
    for (int z = tc.z; z >= 0; --z) {
        const int shift = tc.z - z;
        const int count = 1 << z;
        const int x = ((tc.x >> shift) % count + count) % count;
        if (cachedImage(z, x, tc.y >> shift)) {
            return true;
        }
    }
    return false;
}

uint64_t OnlineTerrainSource::dataVersion(const TileCoord& coord) const
{
    if (!enabled_ || coord.z < 0) {
        return 0;
    }
    const TileCoord tc = elevationQueryTile(coord);
    for (int z = tc.z; z >= 0; --z) {
        const int shift = tc.z - z;
        const int count = 1 << z;
        const int x = ((tc.x >> shift) % count + count) % count;
        const int y = tc.y >> shift;
        if (const CachedTerrainTile* tile = cachedTile(z, x, y)) {
            return tile->version;
        }
    }
    return 0;
}

uint64_t OnlineTerrainSource::localRevision(const TileCoord& coord) const
{
    uint64_t v = localEpoch_;
    if (coord.z < 0) {
        v = mixRevision(v, static_cast<uint64_t>(elevationQueryZoom()));
        return mixRevision(v, dataVersion(coord));
    }
    const TileCoord tc = elevationQueryTile(coord);
    v = mixRevision(v, static_cast<uint64_t>(tc.z));
    v = mixRevision(v, dataVersion(coord));
    const int count = 1 << tc.z;
    for (int dy = -1; dy <= 1; ++dy) {
        const int ny = tc.y + dy;
        if (ny < 0 || ny >= count) {
            continue;
        }
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) {
                continue;
            }
            int nx = tc.x + dx;
            nx = ((nx % count) + count) % count;
            v = mixRevision(v, dataVersion(TileCoord{tc.z, nx, ny}));
        }
    }
    return v;
}

bool OnlineTerrainSource::sampleTileGrid(const TileCoord& coord, int n, float* outElev, quint8* outValid) const
{
    if (!outElev || n <= 0 || !enabled_) {
        return false;
    }
    const TileCoord tc = spatialCoord(coord);
    const int zSample = std::min(elevationQueryZoom(), tc.z);
    const double scale = std::ldexp(1.0, zSample - tc.z);
    const double denom = (n > 1) ? static_cast<double>(n - 1) : 1.0;
    // When the query zoom matches the rendered tile, interior samples all live
    // in the same cached image. Look it up once; right/bottom borders may step
    // into a neighbor tile and still go through sampleAtTileCoords().
    const QImage* tileImg = (zSample == tc.z) ? cachedImage(tc.z, tc.x, tc.y) : nullptr;
    bool any = false;
    for (int iy = 0; iy < n; ++iy) {
        const double v = static_cast<double>(iy) / denom;
        const double gy = (static_cast<double>(tc.y) + v) * scale;
        for (int ix = 0; ix < n; ++ix) {
            const double u = static_cast<double>(ix) / denom;
            const double gx = (static_cast<double>(tc.x) + u) * scale;
            const int idx = iy * n + ix;
            float e = 0.f;
            const bool interior = ix < n - 1 && iy < n - 1;
            const bool ok = (tileImg && interior) ? sampleFromImage(*tileImg, u, v, e)
                                                  : sampleAtTileCoords(gx, gy, zSample, e);
            outElev[idx] = ok ? e : 0.f;
            if (outValid) {
                outValid[idx] = ok ? 1 : 0;
            }
            any = any || ok;
        }
    }
    return any;
}

bool OnlineTerrainSource::sampleTileGridWithMargin(const TileCoord& coord, int n, double margin,
                                                   float* outElev, quint8* outValid) const
{
    if (!outElev || n <= 0 || !enabled_) {
        return false;
    }
    const TileCoord tc = spatialCoord(coord);
    const int zSample = std::min(elevationQueryZoom(), tc.z);
    const double scale = std::ldexp(1.0, zSample - tc.z);
    const double denom = (n > 1) ? static_cast<double>(n - 1) : 1.0;
    const double span = 1.0 + 2.0 * margin;
    const QImage* tileImg = (zSample == tc.z) ? cachedImage(tc.z, tc.x, tc.y) : nullptr;
    // Snap exact tile borders so edge samples consistently use neighbor tiles
    // instead of flipping between own pixel 255 and neighbor pixel 0 due to
    // floating-point rounding.
    const auto snapBorder = [](double t) {
        if (std::abs(t) < 1e-12) {
            return 0.0;
        }
        if (std::abs(t - 1.0) < 1e-12) {
            return 1.0;
        }
        return t;
    };
    bool any = false;
    for (int iy = 0; iy < n; ++iy) {
        const double v = snapBorder(-margin + span * static_cast<double>(iy) / denom);
        const double gy = (static_cast<double>(tc.y) + v) * scale;
        for (int ix = 0; ix < n; ++ix) {
            const double u = snapBorder(-margin + span * static_cast<double>(ix) / denom);
            const double gx = (static_cast<double>(tc.x) + u) * scale;
            const int idx = iy * n + ix;
            float e = 0.f;
            // Fast path: samples strictly inside this tile. Exact right/bottom
            // borders belong to the neighboring tile and go through global
            // tile-coordinate sampling so both sides read identical pixels.
            const bool inTile = u >= 0.0 && u < 1.0 && v >= 0.0 && v < 1.0;
            const bool ok = (tileImg && inTile) ? sampleFromImage(*tileImg, u, v, e)
                                                : sampleAtTileCoords(gx, gy, zSample, e);
            outElev[idx] = ok ? e : 0.f;
            if (outValid) {
                outValid[idx] = ok ? 1 : 0;
            }
            any = any || ok;
        }
    }
    return any;
}

#if defined(MLQT_HAVE_GDAL) && MLQT_HAVE_GDAL
bool GdalTerrainSource::load(const QString& filePath)
{
    valid_ = false;
    GDALAllRegister();
    GDALDataset* ds = static_cast<GDALDataset*>(GDALOpen(filePath.toUtf8().constData(), GA_ReadOnly));
    if (!ds) {
        return false;
    }
    width_ = ds->GetRasterXSize();
    height_ = ds->GetRasterYSize();
    ds->GetGeoTransform(geoTransform_);
    GDALRasterBand* band = ds->GetRasterBand(1);
    int hasNoData = 0;
    nodata_ = static_cast<float>(band->GetNoDataValue(&hasNoData));
    if (!hasNoData) {
        nodata_ = -9999.f;
    }
    data_.resize(static_cast<size_t>(width_ * height_));
    if (band->RasterIO(GF_Read, 0, 0, width_, height_, data_.data(), width_, height_, GDT_Float32, 0, 0)
        != CE_None) {
        GDALClose(ds);
        return false;
    }

    // Assume source already in WGS84 for simplicity when no SRS; otherwise approximate.
    const double minX = geoTransform_[0];
    const double maxY = geoTransform_[3];
    const double maxX = minX + width_ * geoTransform_[1];
    const double minY = maxY + height_ * geoTransform_[5];
    extent_ = Extent(std::min(minX, maxX), std::min(minY, maxY), std::max(minX, maxX),
                     std::max(minY, maxY));

    minElev_ = std::numeric_limits<float>::max();
    maxElev_ = std::numeric_limits<float>::lowest();
    for (float e : data_) {
        if (hasNoData && e == nodata_) {
            continue;
        }
        minElev_ = std::min(minElev_, e);
        maxElev_ = std::max(maxElev_, e);
    }
    GDALClose(ds);
    valid_ = true;
    ++revision_;
    return true;
}

bool GdalTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    outElev = 0.f;
    if (!valid_ || !extent_.contains(lonDeg, latDeg)) {
        return false;
    }
    const double colF = (lonDeg - geoTransform_[0]) / geoTransform_[1];
    const double rowF = (latDeg - geoTransform_[3]) / geoTransform_[5];
    if (colF < 0 || rowF < 0 || colF > width_ - 1 || rowF > height_ - 1) {
        return false;
    }
    const int c0 = static_cast<int>(std::floor(colF));
    const int r0 = static_cast<int>(std::floor(rowF));
    const int c1 = std::min(c0 + 1, width_ - 1);
    const int r1 = std::min(r0 + 1, height_ - 1);
    const float tx = static_cast<float>(colF - c0);
    const float ty = static_cast<float>(rowF - r0);
    const auto at = [&](int r, int c) { return data_[static_cast<size_t>(r * width_ + c)]; };
    const float v00 = at(r0, c0);
    const float v10 = at(r0, c1);
    const float v01 = at(r1, c0);
    const float v11 = at(r1, c1);
    if (v00 == nodata_ || v10 == nodata_ || v01 == nodata_ || v11 == nodata_) {
        return false;
    }
    outElev = bilinear(v00, v10, v01, v11, tx, ty);
    return true;
}
#endif

} // namespace source
} // namespace maplite
