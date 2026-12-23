#include "maplite/source/VectorTileSource.h"

#include "maplite/core/Projection.h"
#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/geom/Geometry.h"
#include "maplite/source/TileCoord.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <memory>

namespace maplite {
namespace source {
namespace {

Coordinate mapTileCoord(const Coordinate& c, const Extent& te, double extent)
{
    const double sx = extent > 0.0 ? extent : 4096.0;
    Coordinate out;
    out.x = te.minX + (c.x / sx) * te.width();
    out.y = te.maxY - (c.y / sx) * te.height();
    out.z = c.z;
    out.hasZ = c.hasZ;
    return out;
}

QVector<Coordinate> mapCoords(const QVector<Coordinate>& in, const Extent& te, double extent)
{
    QVector<Coordinate> out;
    out.reserve(in.size());
    for (const Coordinate& c : in) {
        out.append(mapTileCoord(c, te, extent));
    }
    return out;
}

std::shared_ptr<geom::Geometry> mapGeometry(const std::shared_ptr<geom::Geometry>& src,
                                            const Extent& te, double extent)
{
    if (!src) {
        return nullptr;
    }
    switch (src->type()) {
    case GeometryType::Point: {
        const auto* p = static_cast<const geom::Point*>(src.get());
        if (p->isEmpty()) {
            return std::make_shared<geom::Point>(geom::Point::empty());
        }
        auto out = std::make_shared<geom::Point>(mapTileCoord(p->coordinate(), te, extent));
        return out;
    }
    case GeometryType::LineString: {
        const auto* l = static_cast<const geom::LineString*>(src.get());
        return std::make_shared<geom::LineString>(mapCoords(l->coordinates(), te, extent));
    }
    case GeometryType::Polygon: {
        const auto* p = static_cast<const geom::Polygon*>(src.get());
        QVector<QVector<Coordinate>> rings;
        rings.reserve(p->rings().size());
        for (const auto& r : p->rings()) {
            rings.append(mapCoords(r, te, extent));
        }
        return std::make_shared<geom::Polygon>(rings);
    }
    case GeometryType::MultiPoint: {
        const auto* p = static_cast<const geom::MultiPoint*>(src.get());
        return std::make_shared<geom::MultiPoint>(mapCoords(p->coordinates(), te, extent));
    }
    case GeometryType::MultiLineString: {
        const auto* ml = static_cast<const geom::MultiLineString*>(src.get());
        QVector<QVector<Coordinate>> lines;
        lines.reserve(ml->lines().size());
        for (const auto& l : ml->lines()) {
            lines.append(mapCoords(l, te, extent));
        }
        return std::make_shared<geom::MultiLineString>(lines);
    }
    case GeometryType::MultiPolygon: {
        const auto* mp = static_cast<const geom::MultiPolygon*>(src.get());
        QVector<QVector<QVector<Coordinate>>> polys;
        polys.reserve(mp->polygons().size());
        for (const auto& poly : mp->polygons()) {
            QVector<QVector<Coordinate>> rings;
            for (const auto& r : poly) {
                rings.append(mapCoords(r, te, extent));
            }
            polys.append(rings);
        }
        return std::make_shared<geom::MultiPolygon>(polys);
    }
    case GeometryType::Circle: {
        const auto* c = static_cast<const geom::Circle*>(src.get());
        const double sx = extent > 0.0 ? extent : 4096.0;
        const double scale = te.width() / sx;
        return std::make_shared<geom::Circle>(mapTileCoord(c->center(), te, extent),
                                              c->radius() * scale);
    }
    case GeometryType::GeometryCollection: {
        const auto* gc = static_cast<const geom::GeometryCollection*>(src.get());
        QVector<std::shared_ptr<geom::Geometry>> children;
        for (const auto& child : gc->geometries()) {
            children.append(mapGeometry(child, te, extent));
        }
        return std::make_shared<geom::GeometryCollection>(children);
    }
    default:
        return nullptr;
    }
}

} // namespace

VectorTileSource::VectorTileSource(QObject* parent)
    : QObject(parent)
    , cache_(64)
    , nam_(new QNetworkAccessManager(this))
{
    retryClock_.start();
    retryTimer_ = new QTimer(this);
    retryTimer_->setSingleShot(true);
    connect(retryTimer_, &QTimer::timeout, this, [this]() {
        emit tileRetryRequested();
        emit changed();
    });
}

VectorTileSource::~VectorTileSource()
{
    if (retryTimer_) {
        retryTimer_->stop();
    }
    closeDiskCache();
}

void VectorTileSource::setUrlTemplate(const QString& urlTemplate)
{
    urlTemplate_ = urlTemplate;
    directory_.reset();
    mbtiles_.reset();
    resetSourceState();
    emit changed();
}

void VectorTileSource::setOfflineDirectory(const QString& directory, const QString& pathTemplate)
{
    urlTemplate_.clear();
    mbtiles_.reset();
    directory_ = std::make_unique<OfflineDirectoryTileSource>(this);
    directory_->open(directory, pathTemplate);
    resetSourceState();
    emit changed();
}

bool VectorTileSource::setMbtiles(const QString& filePath)
{
    urlTemplate_.clear();
    directory_.reset();
    mbtiles_ = std::make_unique<MBTilesTileSource>(this);
    const bool ok = mbtiles_->open(filePath);
    resetSourceState();
    emit changed();
    return ok;
}

void VectorTileSource::setFormat(VectorTileFormat format)
{
    if (format_ == format) {
        return;
    }
    format_ = format;
    resetSourceState();
    emit changed();
}

void VectorTileSource::setProjectionCode(const QString& code)
{
    const QString normalized = code.trimmed().toUpper();
    if (projectionCode_ == normalized) {
        return;
    }
    projectionCode_ = normalized;
    emit changed();
}

void VectorTileSource::setTileGrid(const TileGrid& grid)
{
    tileGrid_ = grid;
    emit changed();
}

TileGrid VectorTileSource::effectiveTileGrid() const
{
    if (!tileGrid_.resolutions().isEmpty()) {
        return tileGrid_;
    }
    if (projectionCode_.isEmpty()) {
        return TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    }
    return TileGrid::createForProjection(projectionCode_);
}

bool VectorTileSource::isLocalSource() const
{
    return (mbtiles_ && mbtiles_->isOpen()) || (directory_ && directory_->isOpen());
}

void VectorTileSource::resetSourceState()
{
    const bool wasLoading = !loadingKeys_.isEmpty();
    ++generation_;
    cache_.clear();
    inflight_.clear();
    pendingQueue_.clear();
    pendingKeys_.clear();
    failedRequests_.clear();
    loadingKeys_.clear();
    loadingTotal_ = 0;
    loadingDone_ = 0;
    if (retryTimer_) {
        retryTimer_->stop();
    }
    closeDiskCache();
    if (wasLoading) {
        emit loadEnded();
    }
}

QString VectorTileSource::cacheKey(const TileCoord& coord) const
{
    return QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
}

QString VectorTileSource::urlForCoord(const TileCoord& coord) const
{
    return expandTileUrl(urlTemplate_, coord);
}

QString VectorTileSource::sourceId() const
{
    const QByteArray key = (urlTemplate_ + QLatin1Char('|')
                            + (format_ == VectorTileFormat::GeoJson ? QStringLiteral("geojson")
                                                                     : QStringLiteral("mvt")))
                               .toUtf8();
    return QString::fromLatin1(
               QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex().left(16));
}

QByteArray VectorTileSource::loadLocalRaw(const TileCoord& coord) const
{
    if (mbtiles_ && mbtiles_->isOpen()) {
        return mbtiles_->getRawTile(coord);
    }
    if (directory_ && directory_->isOpen()) {
        const QString path = directory_->rootDir() + QLatin1Char('/')
            + expandTileUrl(QStringLiteral("{z}/{x}/{y}.mvt"), coord);
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            return f.readAll();
        }
        QFile f2(directory_->rootDir() + QLatin1Char('/')
                 + expandTileUrl(QStringLiteral("{z}/{x}/{y}.pbf"), coord));
        if (f2.open(QIODevice::ReadOnly)) {
            return f2.readAll();
        }
    }
    return {};
}

format::MvtTile VectorTileSource::decodeTile(const QByteArray& raw) const
{
    format::MvtTile tile;
    if (raw.isEmpty()) {
        return tile;
    }
    if (format_ == VectorTileFormat::GeoJson) {
        format::GeoJsonFormat geo;
        format::GeoJsonReadOptions opt;
        opt.featureProjection.clear();
        opt.dataProjection.clear();
        auto features = geo.readFeatures(raw, opt);
        format::MvtLayer layer;
        layer.name = QStringLiteral("geojson");
        layer.features = features;
        tile.layers.push_back(layer);
    } else {
        format::MvtFormat mvt;
        tile = mvt.readTile(raw);
    }
    return tile;
}

format::MvtTile VectorTileSource::getMemoryCachedTile(const TileCoord& coord) const
{
    const QString key = cacheKey(coord);
    if (format::MvtTile* cached = cache_.object(key)) {
        return *cached;
    }
    return format::MvtTile{};
}

format::MvtTile VectorTileSource::getTile(const TileCoord& coord) const
{
    const QString key = cacheKey(coord);
    if (format::MvtTile* cached = cache_.object(key)) {
        return *cached;
    }

    QByteArray raw = loadLocalRaw(coord);
    if (raw.isEmpty() && urlTemplate_.isEmpty()) {
        raw = loadRawFromDisk(coord);
    }

    format::MvtTile tile = decodeTile(raw);
    if (!tile.layers.isEmpty()) {
        cache_.insert(key, new format::MvtTile(tile));
    }
    return tile;
}

bool VectorTileSource::hasTile(const TileCoord& coord) const
{
    if (cache_.contains(cacheKey(coord))) {
        return true;
    }
    if (isLocalSource()) {
        return !loadLocalRaw(coord).isEmpty();
    }
    return !loadRawFromDisk(coord).isEmpty();
}

void VectorTileSource::setTileLoadFunction(TileLoadFunction function)
{
    loadFunction_ = std::move(function);
}

void VectorTileSource::setRequestHeaders(const QList<QPair<QByteArray, QByteArray>>& headers)
{
    requestHeaders_ = headers;
}

void VectorTileSource::setRequestTimeoutMs(int ms)
{
    requestTimeoutMs_ = std::clamp(ms, 1, 600000);
}

void VectorTileSource::setRetryBackoff(int initialDelayMs, int maxDelayMs)
{
    retryInitialDelayMs_ = std::clamp(initialDelayMs, 1, 600000);
    retryMaxDelayMs_ = std::clamp(maxDelayMs, retryInitialDelayMs_, 600000);
}

void VectorTileSource::setMaxConcurrentRequests(int count)
{
    maxConcurrent_ = std::clamp(count, 1, 64);
}

void VectorTileSource::setMemoryCacheCapacity(int tiles)
{
    cache_.setMaxCost(std::max(1, tiles));
}

void VectorTileSource::setDiskCacheEnabled(bool enabled)
{
    if (diskCacheEnabled_ == enabled) {
        return;
    }
    diskCacheEnabled_ = enabled;
    closeDiskCache();
}

void VectorTileSource::setCacheDirectory(const QString& dir)
{
    if (cacheDirectory_ == dir) {
        return;
    }
    cacheDirectory_ = dir;
    closeDiskCache();
}

QString VectorTileSource::cacheDirectory() const
{
    if (!cacheDirectory_.isEmpty()) {
        return cacheDirectory_;
    }
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/maplite/vector-tiles");
}

QString VectorTileSource::cacheFilePath() const
{
    if (urlTemplate_.isEmpty() || format_ != VectorTileFormat::Mvt) {
        return QString();
    }
    return cacheDirectory() + QLatin1Char('/') + sourceId() + QStringLiteral(".mbtiles");
}

bool VectorTileSource::ensureDiskCacheOpen() const
{
    if (!diskCacheEnabled_ || urlTemplate_.isEmpty() || format_ != VectorTileFormat::Mvt) {
        return false;
    }
    const QString path = cacheFilePath();
    if (path.isEmpty()) {
        return false;
    }
    if (openDiskPath_ == path && diskCache_.isOpen()) {
        return true;
    }
    closeDiskCache();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QVariantMap meta;
    meta.insert(QStringLiteral("name"), QStringLiteral("MapLiteQt vector tile cache"));
    meta.insert(QStringLiteral("format"), QStringLiteral("pbf"));
    if (!diskCache_.openForWrite(path, meta)) {
        return false;
    }
    openDiskPath_ = path;
    return true;
}

void VectorTileSource::closeDiskCache() const
{
    if (diskCache_.isOpen()) {
        diskCache_.close();
    }
    openDiskPath_.clear();
}

void VectorTileSource::saveRawToDisk(const TileCoord& coord, const QByteArray& raw) const
{
    if (raw.isEmpty() || !diskCacheEnabled_) {
        return;
    }
    if (ensureDiskCacheOpen()) {
        diskCache_.putRawTile(coord, raw);
    }
}

QByteArray VectorTileSource::loadRawFromDisk(const TileCoord& coord) const
{
    if (!diskCacheEnabled_ || urlTemplate_.isEmpty() || format_ != VectorTileFormat::Mvt) {
        return {};
    }
    const QString path = cacheFilePath();
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return {};
    }
    if (!ensureDiskCacheOpen()) {
        return {};
    }
    return diskCache_.getRawTile(coord);
}

void VectorTileSource::setFocusTile(int z, double centerTileX, double centerTileY)
{
    focusZ_ = z;
    focusTileX_ = centerTileX;
    focusTileY_ = centerTileY;
}

void VectorTileSource::notifyQueued(const QString& key, const TileCoord& coord)
{
    if (loadingKeys_.contains(key)) {
        return;
    }
    if (loadingKeys_.isEmpty()) {
        loadingTotal_ = 0;
        loadingDone_ = 0;
        emit loadStarted();
    }
    loadingKeys_.insert(key);
    ++loadingTotal_;
    emit tileLoadStarted(coord);
    emit loadProgress(loadingDone_, loadingTotal_);
}

void VectorTileSource::notifyFinished(const QString& key, const TileCoord& coord)
{
    if (!loadingKeys_.remove(key)) {
        return;
    }
    ++loadingDone_;
    emit tileLoadEnded(coord);
    emit loadProgress(loadingDone_, loadingTotal_);
    if (loadingKeys_.isEmpty()) {
        emit loadEnded();
    }
}

void VectorTileSource::notifyDropped(const QString& key)
{
    if (!loadingKeys_.remove(key)) {
        return;
    }
    loadingTotal_ = std::max(loadingDone_, loadingTotal_ - 1);
    emit loadProgress(loadingDone_, loadingTotal_);
    if (loadingKeys_.isEmpty()) {
        emit loadEnded();
    }
}

void VectorTileSource::noteFailure(const QString& key)
{
    FailedRequest& state = failedRequests_[key];
    ++state.attempts;
    const int shift = std::min(state.attempts - 1, 20);
    const qint64 base = static_cast<qint64>(retryInitialDelayMs_) << shift;
    const qint64 delay = std::min<qint64>(retryMaxDelayMs_, std::max<qint64>(1, base));
    state.nextRetryMs = retryClock_.elapsed() + delay;
    scheduleRetryWake(delay);
}

void VectorTileSource::scheduleRetryWake(qint64 delayMs)
{
    if (!retryTimer_) {
        return;
    }
    delayMs = std::max<qint64>(1, delayMs);
    if (retryTimer_->isActive() && retryTimer_->remainingTime() <= delayMs) {
        return;
    }
    retryTimer_->start(static_cast<int>(std::min<qint64>(delayMs, 60000)));
}

void VectorTileSource::requestTile(const TileCoord& coord, double priority)
{
    if (urlTemplate_.isEmpty() || isLocalSource()) {
        return;
    }
    const QString key = cacheKey(coord);
    if (cache_.contains(key)) {
        return;
    }
    if (inflight_.contains(key) || pendingKeys_.contains(key)) {
        return;
    }
    auto failureIt = failedRequests_.constFind(key);
    if (failureIt != failedRequests_.constEnd()) {
        const qint64 now = retryClock_.elapsed();
        if (now < failureIt->nextRetryMs) {
            scheduleRetryWake(failureIt->nextRetryMs - now);
            return;
        }
        // 冷却结束，保留 attempts 以便连续失败时继续退避。
    }
    double effectivePriority = priority;
    if (focusZ_ == coord.z) {
        const double dx = coord.x + 0.5 - focusTileX_;
        const double dy = coord.y + 0.5 - focusTileY_;
        effectivePriority = dx * dx + dy * dy;
    }
    pendingQueue_.append(PendingRequest{coord, key, effectivePriority});
    pendingKeys_.insert(key);
    std::sort(pendingQueue_.begin(), pendingQueue_.end(),
              [](const PendingRequest& a, const PendingRequest& b) {
                  return a.priority < b.priority;
              });
    notifyQueued(key, coord);
    drainPendingQueue();
}

void VectorTileSource::cancelPendingLoads()
{
    const bool wasLoading = !loadingKeys_.isEmpty();
    ++generation_;
    pendingQueue_.clear();
    pendingKeys_.clear();
    inflight_.clear();
    loadingKeys_.clear();
    loadingTotal_ = 0;
    loadingDone_ = 0;
    if (retryTimer_) {
        retryTimer_->stop();
    }
    if (wasLoading) {
        emit loadEnded();
    }
}

void VectorTileSource::drainPendingQueue()
{
    while (inflight_.size() < maxConcurrent_ && !pendingQueue_.isEmpty()) {
        const PendingRequest next = pendingQueue_.takeFirst();
        pendingKeys_.remove(next.key);
        if (cache_.contains(next.key) || inflight_.contains(next.key)) {
            notifyDropped(next.key);
            continue;
        }
        fetchNetwork(next.coord);
    }
}

void VectorTileSource::fetchNetwork(const TileCoord& coord)
{
    const QString key = cacheKey(coord);
    const QString url = urlForCoord(coord);
    inflight_.insert(key, coord);

    if (loadFunction_) {
        QPointer<VectorTileSource> self(this);
        const uint64_t gen = generation_;
        auto once = std::make_shared<bool>(false);
        TileLoadFunction loader = loadFunction_;
        loader(coord, url,
               [self, coord, key, gen, once](const QByteArray& data, const QString& error) {
                   if (*once) {
                       return;
                   }
                   *once = true;
                   if (!self) {
                       return;
                   }
                   QMetaObject::invokeMethod(
                       self.data(),
                       [self, coord, key, gen, data, error]() {
                           if (!self || self->generation_ != gen) {
                               return;
                           }
                           if (!self->inflight_.contains(key)) {
                               return;
                           }
                           self->inflight_.take(key);
                           self->completeTile(coord, key, data, error);
                       },
                       Qt::QueuedConnection);
               });
        return;
    }

    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MapLiteQt/0.1"));
    for (const auto& header : requestHeaders_) {
        req.setRawHeader(header.first, header.second);
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    req.setTransferTimeout(requestTimeoutMs_);
#endif
    QNetworkReply* reply = nam_->get(req);
    reply->setProperty("tileKey", key);
    reply->setProperty("tileGen", QVariant::fromValue<qulonglong>(generation_));
    connect(reply, &QNetworkReply::finished, this, &VectorTileSource::onNetworkFinished);
}

void VectorTileSource::onNetworkFinished()
{
    auto* reply = qobject_cast<QNetworkReply*>(sender());
    if (!reply) {
        return;
    }
    reply->deleteLater();
    const qulonglong replyGen = reply->property("tileGen").toULongLong();
    if (replyGen != generation_) {
        return;
    }
    const QString key = reply->property("tileKey").toString();
    if (!inflight_.contains(key)) {
        return;
    }
    const TileCoord coord = inflight_.take(key);
    const QString error =
        reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
    completeTile(coord, key, error.isEmpty() ? reply->readAll() : QByteArray(), error);
}

void VectorTileSource::completeTile(const TileCoord& coord, const QString& key,
                                    const QByteArray& rawData, const QString& networkError)
{
    QString error = networkError;
    format::MvtTile tile;
    if (error.isEmpty()) {
        if (rawData.isEmpty()) {
            error = QStringLiteral("empty tile data");
        } else {
            tile = decodeTile(rawData);
            if (tile.layers.isEmpty()) {
                error = format_ == VectorTileFormat::GeoJson
                    ? QStringLiteral("geojson decode failed")
                    : QStringLiteral("mvt decode failed");
            }
        }
    }
    if (!error.isEmpty()) {
        noteFailure(key);
        emit tileFailed(coord, error);
        notifyFinished(key, coord);
        drainPendingQueue();
        return;
    }
    failedRequests_.remove(key);
    cache_.insert(key, new format::MvtTile(tile));
    saveRawToDisk(coord, rawData);
    emit tileReady(coord);
    notifyFinished(key, coord);
    drainPendingQueue();
}

QVector<std::shared_ptr<Feature>> VectorTileSource::featuresForTile(const TileCoord& coord) const
{
    QVector<std::shared_ptr<Feature>> out;
    const format::MvtTile tile = getTile(coord);
    if (tile.layers.isEmpty()) {
        return out;
    }
    const TileGrid grid = effectiveTileGrid();
    const Extent te = grid.tileExtent(coord);
    const QString tileKey = cacheKey(coord);
    for (const format::MvtLayer& layer : tile.layers) {
        const double extent = layer.extent > 0 ? static_cast<double>(layer.extent) : 4096.0;
        int indexInLayer = 0;
        for (const auto& src : layer.features) {
            if (!src || !src->geometry() || src->geometry()->isEmpty()) {
                continue;
            }
            auto mapped = mapGeometry(src->geometry(), te, extent);
            if (!mapped) {
                continue;
            }
            auto feat = std::make_shared<Feature>();
            const QString originalId = src->id();
            if (!originalId.isEmpty()) {
                feat->setId(layer.name + QLatin1Char('/') + originalId);
            } else {
                feat->setId(QStringLiteral("vt:%1:%2:%3").arg(layer.name, tileKey)
                                .arg(indexInLayer));
            }
            QVariantMap props = src->properties();
            props.insert(QStringLiteral("_sourceLayer"), layer.name);
            props.insert(QStringLiteral("_tile"), tileKey);
            if (!src->style()) {
                // Feature-local styles are not transported in MVT.
            }
            feat->setProperties(props);
            feat->setGeometry(mapped);
            out.push_back(feat);
            ++indexInLayer;
        }
    }
    return out;
}

} // namespace source
} // namespace maplite
