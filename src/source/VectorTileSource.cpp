#include "qtopenlayers/source/VectorTileSource.h"
#include "qtopenlayers/feature/GeoJsonFormat.h"
#include "qtopenlayers/source/TileCoord.h"

#include <QFile>

namespace ol {
namespace source {

VectorTileSource::VectorTileSource(QObject* parent)
    : QObject(parent)
    , cache_(64)
{
}

void VectorTileSource::setUrlTemplate(const QString& urlTemplate)
{
    urlTemplate_ = urlTemplate;
    directory_.reset();
    mbtiles_.reset();
    cache_.clear();
    emit changed();
}

void VectorTileSource::setOfflineDirectory(const QString& directory, const QString& pathTemplate)
{
    urlTemplate_.clear();
    mbtiles_.reset();
    directory_ = std::make_unique<OfflineDirectoryTileSource>(this);
    directory_->open(directory, pathTemplate);
    cache_.clear();
    emit changed();
}

bool VectorTileSource::setMbtiles(const QString& filePath)
{
    urlTemplate_.clear();
    directory_.reset();
    mbtiles_ = std::make_unique<MBTilesTileSource>(this);
    const bool ok = mbtiles_->open(filePath);
    cache_.clear();
    emit changed();
    return ok;
}

QByteArray VectorTileSource::loadRaw(const TileCoord& coord) const
{
    if (mbtiles_ && mbtiles_->isOpen()) {
        return mbtiles_->getRawTile(coord);
    }
    if (directory_ && directory_->isOpen()) {
        // Reuse path expansion via OfflineDirectory for binary files.
        const QString path = directory_->rootDir() + QLatin1Char('/')
            + expandTileUrl(QStringLiteral("{z}/{x}/{y}.mvt"), coord);
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            // try .pbf
            QFile f2(directory_->rootDir() + QLatin1Char('/')
                     + expandTileUrl(QStringLiteral("{z}/{x}/{y}.pbf"), coord));
            if (!f2.open(QIODevice::ReadOnly)) {
                return {};
            }
            return f2.readAll();
        }
        return f.readAll();
    }
    if (!urlTemplate_.isEmpty()) {
        // Synchronous network not implemented here; callers should use offline/demo assets.
        Q_UNUSED(urlTemplate_);
    }
    return {};
}

bool VectorTileSource::hasTile(const TileCoord& coord) const
{
    if (mbtiles_ && mbtiles_->isOpen()) {
        return mbtiles_->hasTile(coord);
    }
    return !loadRaw(coord).isEmpty();
}

format::MvtTile VectorTileSource::getTile(const TileCoord& coord) const
{
    const QString key = QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
    if (format::MvtTile* cached = cache_.object(key)) {
        return *cached;
    }

    const QByteArray raw = loadRaw(coord);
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

    cache_.insert(key, new format::MvtTile(tile));
    return tile;
}

} // namespace source
} // namespace ol
