#include "qtopenlayers/source/XYZTileSource.h"
#include "qtopenlayers/format/MvtFormat.h"
#include "qtopenlayers/geom/Geometry.h"
#include "qtopenlayers/source/TileCoord.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <algorithm>
#include <cmath>

namespace ol {
namespace source {
namespace {

QImage renderMvtTileToImage(const QByteArray& rawData, int tileSize = 256)
{
    format::MvtFormat codec;
    const format::MvtTile tile = codec.readTile(rawData);

    QImage img(tileSize, tileSize, QImage::Format_RGBA8888);
    // Soft Amap-like ocean background.
    img.fill(QColor(212, 234, 249));

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);

    for (const format::MvtLayer& layer : tile.layers) {
        const double scale = static_cast<double>(tileSize) / std::max<quint32>(1, layer.extent);
        const QString lname = layer.name.toLower();
        const bool isWater = lname.contains(QStringLiteral("water"));
        const bool isBoundary = lname.contains(QStringLiteral("border"))
            || lname.contains(QStringLiteral("boundary"));
        const bool isRoad = lname.contains(QStringLiteral("road"))
            || lname.contains(QStringLiteral("transport"));
        const bool isGeolines = lname.contains(QStringLiteral("geoline"));

        QColor fillColor = QColor(244, 240, 230);
        QColor strokeColor = QColor(156, 168, 182);
        double penWidth = 0.8;
        if (isWater) {
            fillColor = QColor(186, 222, 246);
            strokeColor = QColor(150, 198, 232);
        } else if (isBoundary) {
            fillColor = Qt::transparent;
            strokeColor = QColor(150, 140, 160, 190);
            penWidth = 1.0;
        } else if (isRoad) {
            fillColor = Qt::transparent;
            strokeColor = QColor(235, 190, 110, 210);
            penWidth = 1.2;
        } else if (isGeolines) {
            fillColor = Qt::transparent;
            strokeColor = QColor(160, 190, 215, 120);
            penWidth = 0.6;
        }

        for (const auto& feat : layer.features) {
            if (!feat || !feat->geometry()) {
                continue;
            }
            const auto* poly = dynamic_cast<const geom::Polygon*>(feat->geometry().get());
            const auto* ls = dynamic_cast<const geom::LineString*>(feat->geometry().get());
            const auto* pt = dynamic_cast<const geom::Point*>(feat->geometry().get());

            if (poly && !poly->rings().isEmpty()) {
                QPainterPath path;
                path.setFillRule(Qt::OddEvenFill);
                for (const auto& ring : poly->rings()) {
                    QPolygonF qpoly;
                    qpoly.reserve(ring.size());
                    for (const Coordinate& c : ring) {
                        qpoly.append(QPointF(c.x * scale, c.y * scale));
                    }
                    if (!qpoly.isEmpty()) {
                        path.addPolygon(qpoly);
                    }
                }
                p.setBrush(fillColor);
                p.setPen(QPen(strokeColor, penWidth));
                p.drawPath(path);
            } else if (ls && ls->coordinates().size() >= 2) {
                QPolygonF qline;
                qline.reserve(ls->coordinates().size());
                for (const Coordinate& c : ls->coordinates()) {
                    qline.append(QPointF(c.x * scale, c.y * scale));
                }
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(strokeColor, penWidth));
                p.drawPolyline(qline);
            } else if (pt) {
                const QPointF pos(pt->coordinate().x * scale, pt->coordinate().y * scale);
                const QString label = feat->property(QStringLiteral("NAME")).toString();
                p.setBrush(QColor(80, 96, 118));
                p.setPen(Qt::NoPen);
                p.drawEllipse(pos, 1.8, 1.8);
                if (!label.isEmpty()) {
                    QFont f = p.font();
                    f.setPointSizeF(7.5);
                    p.setFont(f);
                    p.setPen(QColor(58, 72, 92));
                    p.drawText(pos + QPointF(3.0, 2.5), label);
                }
            }
        }
    }
    p.end();
    return img;
}

} // namespace

XYZTileSource::XYZTileSource(QObject* parent)
    : QObject(parent)
    , memoryCache_(256)
    , nam_(new QNetworkAccessManager(this))
{
    setPreset(BaseMapPreset::OpenStreetMap);
}

QString XYZTileSource::presetUrl(BaseMapPreset preset)
{
    switch (preset) {
    case BaseMapPreset::EsriWorldImagery:
        return QStringLiteral(
            "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}");
    case BaseMapPreset::ArcGISWorldStreet:
        return QStringLiteral(
            "https://server.arcgisonline.com/ArcGIS/rest/services/World_Street_Map/MapServer/tile/{z}/{y}/{x}");
    case BaseMapPreset::MapLibreVector:
        return QStringLiteral("https://demotiles.maplibre.org/tiles/{z}/{x}/{y}.pbf");
    case BaseMapPreset::CartoVoyager:
        return QStringLiteral("https://a.basemaps.cartocdn.com/rastertiles/voyager/{z}/{x}/{y}.png");
    case BaseMapPreset::OfflineGrid:
        return QString();
    case BaseMapPreset::OpenStreetMap:
    default:
        return QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png");
    }
}

void XYZTileSource::setUrlTemplate(const QString& urlTemplate)
{
    urlTemplate_ = urlTemplate;
    preset_ = BaseMapPreset::OpenStreetMap;
    setOfflineMode(urlTemplate_.isEmpty());
    resetCacheForSourceChange();
    emit sourceChanged();
}

void XYZTileSource::setPreset(BaseMapPreset preset)
{
    preset_ = preset;
    urlTemplate_ = presetUrl(preset);
    setOfflineMode(preset == BaseMapPreset::OfflineGrid);
    resetCacheForSourceChange();
    emit sourceChanged();
}

void XYZTileSource::resetCacheForSourceChange()
{
    ++generation_;
    consecutiveFailures_ = 0;
    memoryCache_.clear();
    inflight_.clear();
    pendingQueue_.clear();
    pendingKeys_.clear();
    pendingDiskQueue_.clear();
    pendingDiskKeys_.clear();
    diskTimerScheduled_ = false;
    recentFailures_.clear();
    closeCache();
}

void XYZTileSource::setOfflineMode(bool offline)
{
    if (offlineMode_ == offline) {
        return;
    }
    offlineMode_ = offline;
    emit offlineModeChanged(offlineMode_);
}

void XYZTileSource::setMemoryCacheCapacity(int tiles)
{
    memoryCache_.setMaxCost(std::max(1, tiles));
}

void XYZTileSource::setDiskCacheEnabled(bool enabled)
{
    if (diskCacheEnabled_ == enabled) {
        return;
    }
    diskCacheEnabled_ = enabled;
    if (!diskCacheEnabled_) {
        closeCache();
        pendingDiskQueue_.clear();
        pendingDiskKeys_.clear();
    }
}

void XYZTileSource::setCacheDirectory(const QString& dir)
{
    if (cacheDirectory_ == dir) {
        return;
    }
    cacheDirectory_ = dir;
    closeCache();
    pendingDiskQueue_.clear();
    pendingDiskKeys_.clear();
}

QString XYZTileSource::cacheDirectory() const
{
    if (!cacheDirectory_.isEmpty()) {
        return cacheDirectory_;
    }
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/qtopenlayers/tiles");
}

QString XYZTileSource::cacheFilePath() const
{
    if (preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()) {
        return QString();
    }
    return cacheDirectory() + QLatin1Char('/') + sourceId() + QStringLiteral(".mbtiles");
}

QString XYZTileSource::sourceId() const
{
    if (preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()) {
        return QStringLiteral("offline");
    }
    if (urlTemplate_ == presetUrl(BaseMapPreset::OpenStreetMap)) {
        return QStringLiteral("osm");
    }
    if (urlTemplate_ == presetUrl(BaseMapPreset::EsriWorldImagery)) {
        return QStringLiteral("esri_imagery");
    }
    if (urlTemplate_ == presetUrl(BaseMapPreset::ArcGISWorldStreet)) {
        return QStringLiteral("arcgis_street");
    }
    if (urlTemplate_ == presetUrl(BaseMapPreset::MapLibreVector)) {
        return QStringLiteral("maplibre_vector");
    }
    if (urlTemplate_ == presetUrl(BaseMapPreset::CartoVoyager)) {
        return QStringLiteral("carto_voyager");
    }
    const QByteArray hash =
        QCryptographicHash::hash(urlTemplate_.toUtf8(), QCryptographicHash::Sha1).toHex().left(12);
    return QStringLiteral("custom_") + QString::fromLatin1(hash);
}

QString XYZTileSource::cacheKey(const TileCoord& coord) const
{
    return QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
}

QString XYZTileSource::diskPath(const TileCoord& coord) const
{
    Q_UNUSED(coord);
    return cacheFilePath();
}

void XYZTileSource::closeCache() const
{
    if (mbtilesCache_.isOpen()) {
        mbtilesCache_.close();
    }
    openCachePath_.clear();
}

bool XYZTileSource::ensureCacheOpen() const
{
    if (!diskCacheEnabled_) {
        closeCache();
        return false;
    }
    const QString target = cacheFilePath();
    if (target.isEmpty()) {
        closeCache();
        return false;
    }
    if (mbtilesCache_.isOpen() && openCachePath_ == target) {
        return true;
    }
    QVariantMap meta;
    meta.insert(QStringLiteral("name"), sourceId());
    meta.insert(QStringLiteral("format"), QStringLiteral("png"));
    meta.insert(QStringLiteral("type"), QStringLiteral("baselayer"));
    meta.insert(QStringLiteral("description"), urlTemplate_);
    if (!mbtilesCache_.openForWrite(target, meta)) {
        openCachePath_.clear();
        return false;
    }
    openCachePath_ = target;
    return true;
}

bool XYZTileSource::hasDiskTile(const TileCoord& coord) const
{
    if (!ensureCacheOpen()) {
        return false;
    }
    return mbtilesCache_.hasTile(coord);
}

QImage XYZTileSource::loadFromDisk(const TileCoord& coord) const
{
    if (!ensureCacheOpen()) {
        return QImage();
    }
    return mbtilesCache_.getRasterTile(coord);
}

void XYZTileSource::saveToDisk(const TileCoord& coord, const QByteArray& rawData) const
{
    if (rawData.isEmpty() || !ensureCacheOpen()) {
        return;
    }
    mbtilesCache_.putRawTile(coord, rawData);
}

void XYZTileSource::saveToDisk(const TileCoord& coord, const QImage& image) const
{
    if (image.isNull() || !ensureCacheOpen()) {
        return;
    }
    mbtilesCache_.putRasterTile(coord, image, "PNG");
}

QImage XYZTileSource::makeFallback(const TileCoord& coord) const
{
    return ProceduralTileGenerator::generate(coord);
}

QImage XYZTileSource::getTile(const TileCoord& coord)
{
    const QString key = cacheKey(coord);
    if (QImage* cached = memoryCache_.object(key)) {
        return *cached;
    }

    QImage disk = loadFromDisk(coord);
    if (!disk.isNull()) {
        memoryCache_.insert(key, new QImage(disk));
        return disk;
    }

    if (offlineMode_ || preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()) {
        QImage fallback = makeFallback(coord);
        memoryCache_.insert(key, new QImage(fallback));
        return fallback;
    }

    requestTile(coord);
    QImage fallback = makeFallback(coord);
    return fallback;
}

QImage XYZTileSource::getMemoryCachedTile(const TileCoord& coord) const
{
    const QString key = cacheKey(coord);
    if (QImage* cached = memoryCache_.object(key)) {
        return *cached;
    }
    return QImage();
}

double XYZTileSource::computePriority(const TileCoord& coord) const
{
    if (focusZ_ < 0) {
        return 0.0;
    }
    const double dx = (coord.x + 0.5) - focusTileX_;
    const double dy = (coord.y + 0.5) - focusTileY_;
    const double dist2 = dx * dx + dy * dy;
    if (coord.z == focusZ_) {
        return dist2;
    }
    const double zoomDiff = std::abs(coord.z - focusZ_);
    return 1e6 + zoomDiff * 1e5 + dist2;
}

void XYZTileSource::reprioritizePending()
{
    auto sortQueue = [this](QList<PendingRequest>& queue) {
        for (PendingRequest& req : queue) {
            req.priority = computePriority(req.coord);
        }
        std::sort(queue.begin(), queue.end(), [](const PendingRequest& a, const PendingRequest& b) {
            return a.priority < b.priority;
        });
    };
    sortQueue(pendingQueue_);
    sortQueue(pendingDiskQueue_);
}

void XYZTileSource::setFocusTile(int z, double centerTileX, double centerTileY)
{
    if (focusZ_ == z && std::abs(focusTileX_ - centerTileX) < 1e-3
        && std::abs(focusTileY_ - centerTileY) < 1e-3) {
        return;
    }
    focusZ_ = z;
    focusTileX_ = centerTileX;
    focusTileY_ = centerTileY;
    reprioritizePending();
}

void XYZTileSource::scheduleDiskLoad()
{
    if (diskTimerScheduled_ || pendingDiskQueue_.isEmpty()) {
        return;
    }
    diskTimerScheduled_ = true;
    QTimer::singleShot(0, this, &XYZTileSource::processNextDiskTile);
}

void XYZTileSource::processNextDiskTile()
{
    diskTimerScheduled_ = false;
    while (!pendingDiskQueue_.isEmpty()) {
        const PendingRequest req = pendingDiskQueue_.takeFirst();
        pendingDiskKeys_.remove(req.key);
        if (memoryCache_.contains(req.key)) {
            continue;
        }
        QImage disk = loadFromDisk(req.coord);
        if (!disk.isNull()) {
            memoryCache_.insert(req.key, new QImage(disk));
            emit tileReady(req.coord, disk);
            // Yield back to the event loop so each loaded tile paints individually.
            if (!pendingDiskQueue_.isEmpty()) {
                scheduleDiskLoad();
            }
            return;
        }
        // Disk file missing or unreadable; fall back to network request.
        if (!offlineMode_ && !urlTemplate_.isEmpty() && !inflight_.contains(req.key)
            && !pendingKeys_.contains(req.key)) {
            pendingQueue_.append(PendingRequest{req.coord, req.key, computePriority(req.coord)});
            pendingKeys_.insert(req.key);
            reprioritizePending();
            drainPendingQueue();
        }
    }
}

void XYZTileSource::requestTile(const TileCoord& coord, double priority)
{
    const QString key = cacheKey(coord);
    if (memoryCache_.contains(key)) {
        return;
    }
    if (offlineMode_ || preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()) {
        if (preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()) {
            const QImage fallback = makeFallback(coord);
            memoryCache_.insert(key, new QImage(fallback));
            emit tileReady(coord, fallback);
        }
        return;
    }
    if (inflight_.contains(key) || recentFailures_.contains(key)) {
        return;
    }
    const double effectivePriority = (focusZ_ >= 0) ? computePriority(coord) : priority;

    if (pendingDiskKeys_.contains(key)) {
        for (PendingRequest& req : pendingDiskQueue_) {
            if (req.key == key) {
                req.priority = effectivePriority;
                break;
            }
        }
        reprioritizePending();
        return;
    }
    if (pendingKeys_.contains(key)) {
        for (PendingRequest& req : pendingQueue_) {
            if (req.key == key) {
                req.priority = effectivePriority;
                break;
            }
        }
        reprioritizePending();
        return;
    }

    if (hasDiskTile(coord)) {
        constexpr int kMaxPendingDiskQueue = 160;
        pendingDiskQueue_.append(PendingRequest{coord, key, effectivePriority});
        pendingDiskKeys_.insert(key);
        std::sort(pendingDiskQueue_.begin(), pendingDiskQueue_.end(),
                  [](const PendingRequest& a, const PendingRequest& b) {
                      return a.priority < b.priority;
                  });
        while (pendingDiskQueue_.size() > kMaxPendingDiskQueue) {
            const PendingRequest dropped = pendingDiskQueue_.takeLast();
            pendingDiskKeys_.remove(dropped.key);
        }
        scheduleDiskLoad();
        return;
    }

    pendingQueue_.append(PendingRequest{coord, key, effectivePriority});
    pendingKeys_.insert(key);
    std::sort(pendingQueue_.begin(), pendingQueue_.end(),
              [](const PendingRequest& a, const PendingRequest& b) {
                  return a.priority < b.priority;
              });
    drainPendingQueue();
}

void XYZTileSource::drainPendingQueue()
{
    constexpr int kMaxPendingQueue = 160;
    if (pendingQueue_.size() > kMaxPendingQueue) {
        while (pendingQueue_.size() > kMaxPendingQueue) {
            const PendingRequest dropped = pendingQueue_.takeLast();
            pendingKeys_.remove(dropped.key);
        }
    }
    while (inflight_.size() < maxConcurrent_ && !pendingQueue_.isEmpty()) {
        if (offlineMode_ || urlTemplate_.isEmpty()) {
            pendingQueue_.clear();
            pendingKeys_.clear();
            return;
        }
        const PendingRequest next = pendingQueue_.takeFirst();
        pendingKeys_.remove(next.key);
        if (memoryCache_.contains(next.key) || inflight_.contains(next.key)) {
            continue;
        }
        fetchNetwork(next.coord);
    }
}

void XYZTileSource::fetchNetwork(const TileCoord& coord)
{
    const QString key = cacheKey(coord);
    const QString url = expandTileUrl(urlTemplate_, coord);
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("QtOpenLayers/0.1"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    req.setTransferTimeout(5000);
#endif
    QNetworkReply* reply = nam_->get(req);
    reply->setProperty("tileKey", key);
    reply->setProperty("tileGen", QVariant::fromValue<qulonglong>(generation_));
    inflight_.insert(key, coord);
    connect(reply, &QNetworkReply::finished, this, &XYZTileSource::onNetworkFinished);
}

void XYZTileSource::onNetworkFinished()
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
    const TileCoord coord = inflight_.take(key);

    if (reply->error() != QNetworkReply::NoError) {
        if (recentFailures_.size() >= 1024) {
            recentFailures_.clear();
        }
        recentFailures_.insert(key);
        ++consecutiveFailures_;
        if (consecutiveFailures_ >= 8) {
            setOfflineMode(true);
        }
        emit tileFailed(coord, reply->errorString());
        drainPendingQueue();
        return;
    }

    consecutiveFailures_ = 0;
    recentFailures_.remove(key);
    const QByteArray rawData = reply->readAll();
    const bool isVectorTile = (preset_ == BaseMapPreset::MapLibreVector)
        || urlTemplate_.endsWith(QStringLiteral(".pbf"), Qt::CaseInsensitive)
        || urlTemplate_.endsWith(QStringLiteral(".mvt"), Qt::CaseInsensitive);

    QImage image;
    if (isVectorTile) {
        image = renderMvtTileToImage(rawData, 256);
        if (image.isNull()) {
            recentFailures_.insert(key);
            emit tileFailed(coord, QStringLiteral("mvt decode failed"));
            drainPendingQueue();
            return;
        }
        saveToDisk(coord, image);
    } else {
        if (!image.loadFromData(rawData)) {
            recentFailures_.insert(key);
            emit tileFailed(coord, QStringLiteral("decode failed"));
            drainPendingQueue();
            return;
        }
        saveToDisk(coord, rawData);
    }

    memoryCache_.insert(key, new QImage(image));
    emit tileReady(coord, image);
    drainPendingQueue();
}

} // namespace source
} // namespace ol
