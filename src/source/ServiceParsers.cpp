#include "maplite/source/ServiceParsers.h"

#include "maplite/core/Projection.h"
#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/geom/Geometry.h"

#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <zlib.h>

namespace maplite {
namespace source {
namespace {

QJsonObject parseJsonObject(const QByteArray& data, bool* ok = nullptr)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (ok) *ok = pe.error == QJsonParseError::NoError && doc.isObject();
    return doc.isObject() ? doc.object() : QJsonObject();
}

QString stripTrailingSlash(QString s)
{
    while (s.endsWith(QLatin1Char('/'))) s.chop(1);
    return s;
}

QByteArray gzipDecompress(const QByteArray& input, bool* ok)
{
    if (ok) *ok = false;
    if (input.isEmpty()) return {};
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, 15 + 32) != Z_OK) return {};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.constData()));
    zs.avail_in = static_cast<uInt>(input.size());
    QByteArray out;
    char buf[16384];
    int ret = Z_OK;
    while (ret == Z_OK) {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        ret = inflate(&zs, Z_NO_FLUSH);
        const int produced = static_cast<int>(sizeof(buf) - zs.avail_out);
        if (produced > 0) out.append(buf, produced);
    }
    inflateEnd(&zs);
    if (ok) *ok = (ret == Z_STREAM_END);
    return out;
}

QString queryWithParams(const QString& base, const QList<QPair<QString, QString>>& items)
{
    QUrl url(base);
    QUrlQuery q(url);
    for (const auto& it : items) {
        if (it.first.isEmpty()) continue;
        q.removeAllQueryItems(it.first);
        q.addQueryItem(it.first, it.second);
    }
    url.setQuery(q);
    return url.toString(QUrl::FullyEncoded);
}

QJsonObject coordinateToArcGisGeometry(const std::shared_ptr<geom::Geometry>& g)
{
    QJsonObject obj;
    if (!g) return obj;
    switch (g->type()) {
    case GeometryType::Point: {
        const auto& p = static_cast<const geom::Point&>(*g);
        obj.insert(QStringLiteral("x"), p.coordinate().x);
        obj.insert(QStringLiteral("y"), p.coordinate().y);
        break;
    }
    case GeometryType::MultiPoint: {
        const auto& mp = static_cast<const geom::MultiPoint&>(*g);
        QJsonArray pts;
        for (const Coordinate& c : mp.coordinates()) pts.append(QJsonArray{c.x, c.y});
        obj.insert(QStringLiteral("points"), pts);
        break;
    }
    case GeometryType::LineString: {
        const auto& l = static_cast<const geom::LineString&>(*g);
        QJsonArray path;
        for (const Coordinate& c : l.coordinates()) path.append(QJsonArray{c.x, c.y});
        obj.insert(QStringLiteral("paths"), QJsonArray{path});
        break;
    }
    case GeometryType::MultiLineString: {
        const auto& ml = static_cast<const geom::MultiLineString&>(*g);
        QJsonArray paths;
        for (const auto& line : ml.lines()) {
            QJsonArray path;
            for (const Coordinate& c : line) path.append(QJsonArray{c.x, c.y});
            paths.append(path);
        }
        obj.insert(QStringLiteral("paths"), paths);
        break;
    }
    case GeometryType::Polygon: {
        const auto& p = static_cast<const geom::Polygon&>(*g);
        QJsonArray rings;
        for (const auto& ring : p.rings()) {
            QJsonArray r;
            for (const Coordinate& c : ring) r.append(QJsonArray{c.x, c.y});
            rings.append(r);
        }
        obj.insert(QStringLiteral("rings"), rings);
        break;
    }
    case GeometryType::MultiPolygon: {
        const auto& mp = static_cast<const geom::MultiPolygon&>(*g);
        QJsonArray rings;
        for (const auto& poly : mp.polygons()) {
            for (const auto& ring : poly) {
                QJsonArray r;
                for (const Coordinate& c : ring) r.append(QJsonArray{c.x, c.y});
                rings.append(r);
            }
        }
        obj.insert(QStringLiteral("rings"), rings);
        break;
    }
    default:
        break;
    }
    return obj;
}

} // namespace

// ---------------------------------------------------------------------------
// ArcGisRestSource
// ---------------------------------------------------------------------------

TileGrid ArcGisRestSource::tileGridFromMetadata(const QByteArray& metadataJson, bool* ok)
{
    if (ok) *ok = false;
    bool parsed = false;
    const QJsonObject root = parseJsonObject(metadataJson, &parsed);
    if (!parsed) return TileGrid();
    const QJsonObject tileInfo = root.value(QStringLiteral("tileInfo")).toObject();
    if (tileInfo.isEmpty()) return TileGrid();
    const int tileSize = tileInfo.value(QStringLiteral("rows")).toInt(256);
    const QJsonObject originObj = tileInfo.value(QStringLiteral("origin")).toObject();
    const Coordinate origin(originObj.value(QStringLiteral("x")).toDouble(),
                            originObj.value(QStringLiteral("y")).toDouble());
    QVector<QPair<int, double>> lods;
    for (const QJsonValue& lv : tileInfo.value(QStringLiteral("lods")).toArray()) {
        const QJsonObject lo = lv.toObject();
        const int level = lo.value(QStringLiteral("level")).toInt();
        const double res = lo.value(QStringLiteral("resolution")).toDouble();
        if (res > 0.0) lods.append({level, res});
    }
    if (lods.isEmpty()) return TileGrid();
    std::sort(lods.begin(), lods.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    QVector<double> resolutions;
    for (const auto& l : lods) resolutions.append(l.second);
    Extent extent;
    const QJsonObject fullExtent = root.value(QStringLiteral("fullExtent")).toObject();
    if (fullExtent.contains(QStringLiteral("xmin"))) {
        extent = Extent(fullExtent.value(QStringLiteral("xmin")).toDouble(),
                        fullExtent.value(QStringLiteral("ymin")).toDouble(),
                        fullExtent.value(QStringLiteral("xmax")).toDouble(),
                        fullExtent.value(QStringLiteral("ymax")).toDouble());
    } else {
        const double topRes = resolutions.first();
        const double width = tileSize * topRes * static_cast<double>(1 << (resolutions.size() - 1));
        extent = Extent(origin.x, origin.y - width, origin.x + width, origin.y);
    }
    if (ok) *ok = true;
    return TileGrid(extent, origin, resolutions, tileSize);
}

QString ArcGisRestSource::tileUrl(const QString& serviceUrl, const TileCoord& coord)
{
    return stripTrailingSlash(serviceUrl)
        + QStringLiteral("/tile/%1/%2/%3").arg(coord.z).arg(coord.y).arg(coord.x);
}

QString ArcGisRestSource::exportImageUrl(const QString& imageServiceUrl, const Extent& extent,
                                         int widthPx, int heightPx, const QString& imageSR,
                                         const QString& format, const QVariantMap& extra)
{
    if (imageServiceUrl.trimmed().isEmpty() || !extent.isValid() || widthPx <= 0 || heightPx <= 0) {
        return QString();
    }
    QList<QPair<QString, QString>> items;
    items.append({QStringLiteral("bbox"),
                  QStringLiteral("%1,%2,%3,%4").arg(extent.minX, 0, 'g', 15)
                      .arg(extent.minY, 0, 'g', 15).arg(extent.maxX, 0, 'g', 15)
                      .arg(extent.maxY, 0, 'g', 15)});
    items.append({QStringLiteral("bboxSR"), imageSR});
    items.append({QStringLiteral("imageSR"), imageSR});
    items.append({QStringLiteral("size"), QStringLiteral("%1,%2").arg(widthPx).arg(heightPx)});
    items.append({QStringLiteral("format"), format});
    items.append({QStringLiteral("transparent"), QStringLiteral("true")});
    items.append({QStringLiteral("f"), QStringLiteral("image")});
    for (auto it = extra.cbegin(); it != extra.cend(); ++it) {
        items.append({it.key(), it.value().toString()});
    }
    return queryWithParams(stripTrailingSlash(imageServiceUrl) + QStringLiteral("/exportImage"),
                           items);
}

QString ArcGisRestSource::featureQueryUrl(const QString& featureServiceUrl, int layerId,
                                          const QVariantMap& params)
{
    QList<QPair<QString, QString>> items;
    items.append({QStringLiteral("f"), QStringLiteral("json")});
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        const QString key = it.key();
        QString value;
        if (it.value().type() == QVariant::StringList) {
            value = it.value().toStringList().join(QLatin1Char(','));
        } else if (it.value().type() == QVariant::Map) {
            value = QString::fromUtf8(QJsonDocument::fromVariant(it.value()).toJson(QJsonDocument::Compact));
        } else {
            value = it.value().toString();
        }
        items.append({key, value});
    }
    return queryWithParams(
        stripTrailingSlash(featureServiceUrl) + QStringLiteral("/%1/query").arg(layerId), items);
}

QString ArcGisRestSource::applyEditsUrl(const QString& featureServiceUrl, int layerId)
{
    return stripTrailingSlash(featureServiceUrl) + QStringLiteral("/%1/applyEdits").arg(layerId);
}

QVector<std::shared_ptr<Feature>> ArcGisRestSource::parseQueryResponse(
    const QByteArray& json, const QString& dataProjection, const QString& featureProjection)
{
    QVector<std::shared_ptr<Feature>> out;
    const QJsonObject root = parseJsonObject(json);
    const QJsonArray features = root.value(QStringLiteral("features")).toArray();
    int idx = 0;
    for (const QJsonValue& fv : features) {
        const QJsonObject fo = fv.toObject();
        const QJsonObject attrs = fo.value(QStringLiteral("attributes")).toObject();
        const QJsonObject geomObj = fo.value(QStringLiteral("geometry")).toObject();
        std::shared_ptr<geom::Geometry> g;
        if (geomObj.contains(QStringLiteral("rings"))) {
            QVector<QVector<Coordinate>> rings;
            for (const QJsonValue& rv : geomObj.value(QStringLiteral("rings")).toArray()) {
                QVector<Coordinate> ring;
                for (const QJsonValue& pv : rv.toArray()) {
                    const QJsonArray pa = pv.toArray();
                    if (pa.size() >= 2) ring.append(Coordinate(pa.at(0).toDouble(), pa.at(1).toDouble()));
                }
                if (!ring.isEmpty()) rings.append(ring);
            }
            if (!rings.isEmpty()) g = std::make_shared<geom::Polygon>(rings);
        } else if (geomObj.contains(QStringLiteral("paths"))) {
            QVector<QVector<Coordinate>> paths;
            for (const QJsonValue& pv : geomObj.value(QStringLiteral("paths")).toArray()) {
                QVector<Coordinate> line;
                for (const QJsonValue& pt : pv.toArray()) {
                    const QJsonArray pa = pt.toArray();
                    if (pa.size() >= 2) line.append(Coordinate(pa.at(0).toDouble(), pa.at(1).toDouble()));
                }
                if (!line.isEmpty()) paths.append(line);
            }
            if (paths.size() == 1) g = std::make_shared<geom::LineString>(paths.first());
            else if (paths.size() > 1) g = std::make_shared<geom::MultiLineString>(paths);
        } else if (geomObj.contains(QStringLiteral("points"))) {
            QVector<Coordinate> pts;
            for (const QJsonValue& pv : geomObj.value(QStringLiteral("points")).toArray()) {
                const QJsonArray pa = pv.toArray();
                if (pa.size() >= 2) pts.append(Coordinate(pa.at(0).toDouble(), pa.at(1).toDouble()));
            }
            g = std::make_shared<geom::MultiPoint>(pts);
        } else if (geomObj.contains(QStringLiteral("x")) && geomObj.contains(QStringLiteral("y"))) {
            g = std::make_shared<geom::Point>(Coordinate(geomObj.value(QStringLiteral("x")).toDouble(),
                                                         geomObj.value(QStringLiteral("y")).toDouble()));
        }
        if (!g) continue;
        auto f = std::make_shared<Feature>();
        const QString oid = attrs.value(QStringLiteral("OBJECTID")).toVariant().toString();
        f->setId(oid.isEmpty() ? QStringLiteral("arcgis-%1").arg(++idx) : oid);
        for (auto it = attrs.constBegin(); it != attrs.constEnd(); ++it) {
            f->properties().insert(it.key(), it.value().toVariant());
        }
        if (!dataProjection.isEmpty() && !featureProjection.isEmpty()
            && dataProjection.compare(featureProjection, Qt::CaseInsensitive) != 0) {
            g->transform(dataProjection, featureProjection);
        }
        f->setGeometry(g);
        out.append(f);
    }
    return out;
}

QJsonObject ArcGisRestSource::buildApplyEditsBody(const QVector<std::shared_ptr<Feature>>& adds,
                                                  const QVector<std::shared_ptr<Feature>>& updates,
                                                  const QVector<QJsonObject>& deletes)
{
    QJsonObject root;
    auto convert = [](const QVector<std::shared_ptr<Feature>>& features) {
        QJsonArray arr;
        for (const auto& f : features) {
            if (!f) continue;
            QJsonObject obj;
            QJsonObject attrs;
            for (auto it = f->properties().cbegin(); it != f->properties().cend(); ++it) {
                attrs.insert(it.key(), QJsonValue::fromVariant(it.value()));
            }
            obj.insert(QStringLiteral("attributes"), attrs);
            if (f->geometry()) obj.insert(QStringLiteral("geometry"), coordinateToArcGisGeometry(f->geometry()));
            arr.append(obj);
        }
        return arr;
    };
    root.insert(QStringLiteral("adds"), convert(adds));
    root.insert(QStringLiteral("updates"), convert(updates));
    root.insert(QStringLiteral("deletes"), QJsonArray::fromVariantList(QVariantList(deletes.begin(), deletes.end())));
    // QJsonArray from QJsonObject conversions:
    QJsonArray delArr;
    for (const QJsonObject& d : deletes) delArr.append(d);
    root.insert(QStringLiteral("deletes"), delArr);
    root.insert(QStringLiteral("f"), QStringLiteral("json"));
    return root;
}

bool ArcGisRestSource::parseError(const QByteArray& json, QString* error)
{
    const QJsonObject root = parseJsonObject(json);
    if (!root.contains(QStringLiteral("error"))) {
        if (error) error->clear();
        return false;
    }
    const QJsonObject e = root.value(QStringLiteral("error")).toObject();
    if (error) {
        *error = QStringLiteral("ArcGIS error %1: %2")
                     .arg(e.value(QStringLiteral("code")).toInt())
                     .arg(e.value(QStringLiteral("message")).toString());
    }
    return true;
}

// ---------------------------------------------------------------------------
// WfsSource
// ---------------------------------------------------------------------------

QString WfsSource::getFeatureUrl(const QString& baseUrl, const QString& typeNames,
                                 const QString& version, const Extent* bbox,
                                 const QString& srsName, int count, int startIndex,
                                 const QString& outputFormat)
{
    if (baseUrl.trimmed().isEmpty() || typeNames.trimmed().isEmpty()) {
        return QString();
    }
    const bool v2 = version.startsWith(QStringLiteral("2"));
    QList<QPair<QString, QString>> items;
    items.append({QStringLiteral("SERVICE"), QStringLiteral("WFS")});
    items.append({QStringLiteral("VERSION"), version});
    items.append({QStringLiteral("REQUEST"), QStringLiteral("GetFeature")});
    items.append({v2 ? QStringLiteral("TYPENAMES") : QStringLiteral("TYPENAME"), typeNames});
    items.append({QStringLiteral("SRSNAME"), srsName});
    items.append({QStringLiteral("OUTPUTFORMAT"), outputFormat});
    if (count > 0) {
        items.append({v2 ? QStringLiteral("COUNT") : QStringLiteral("MAXFEATURES"),
                      QString::number(count)});
    }
    if (startIndex > 0) {
        items.append({QStringLiteral("STARTINDEX"), QString::number(startIndex)});
    }
    if (bbox && bbox->isValid()) {
        items.append({QStringLiteral("BBOX"),
                      QStringLiteral("%1,%2,%3,%4,%5")
                          .arg(bbox->minX, 0, 'g', 15).arg(bbox->minY, 0, 'g', 15)
                          .arg(bbox->maxX, 0, 'g', 15).arg(bbox->maxY, 0, 'g', 15)
                          .arg(srsName)});
    }
    return queryWithParams(baseUrl, items);
}

QVector<std::shared_ptr<Feature>> WfsSource::parseGeoJson(
    const QByteArray& data, const QString& dataProjection, const QString& featureProjection)
{
    format::GeoJsonFormat fmt;
    format::GeoJsonReadOptions opt;
    opt.dataProjection = dataProjection;
    opt.featureProjection = featureProjection;
    return fmt.readFeatures(data, opt);
}

// ---------------------------------------------------------------------------
// UtfGrid
// ---------------------------------------------------------------------------

UtfGrid UtfGrid::parse(const QByteArray& json, int tileSize)
{
    UtfGrid out;
    out.tileSize_ = tileSize > 0 ? tileSize : 256;
    bool ok = false;
    const QJsonObject root = parseJsonObject(json, &ok);
    if (!ok) return out;
    out.cols_ = root.value(QStringLiteral("cols")).toInt();
    out.rows_ = root.value(QStringLiteral("rows")).toInt();
    const QString grid = root.value(QStringLiteral("grid")).toString();
    if ((out.cols_ <= 0 || out.rows_ <= 0) && !grid.isEmpty()) {
        out.cols_ = 4;
        out.rows_ = static_cast<int>(std::ceil(grid.size() / 4.0));
    }
    if (grid.isEmpty() || out.cols_ <= 0 || out.rows_ <= 0) {
        out.cells_.clear();
        return out;
    }
    const QJsonArray keysArr = root.value(QStringLiteral("keys")).toArray();
    for (const QJsonValue& kv : keysArr) out.keys_.append(kv.toString());
    out.data_ = root.value(QStringLiteral("data")).toObject();
    out.cells_.reserve(out.cols_ * out.rows_);
    const int cellCount = out.cols_ * out.rows_;
    for (int i = 0; i < cellCount; ++i) {
        const int ch = i < grid.size() ? grid.at(i).unicode() : 32;
        const int keyIndex = ch - 32;
        out.cells_.append(keyIndex >= 0 && keyIndex < out.keys_.size() ? keyIndex : -1);
    }
    return out;
}

QString UtfGrid::keyAt(int x, int y) const
{
    if (x < 0 || y < 0 || x >= cols_ || y >= rows_ || cells_.isEmpty()) return QString();
    const int idx = cells_.value(y * cols_ + x, -1);
    if (idx < 0 || idx >= keys_.size()) return QString();
    return keys_.at(idx);
}

QVariantMap UtfGrid::dataForKey(const QString& key) const
{
    if (key.isEmpty()) return {};
    return data_.value(key).toObject().toVariantMap();
}

QVariantMap UtfGrid::queryAtPixel(int px, int py) const
{
    if (cols_ <= 0 || rows_ <= 0 || tileSize_ <= 0 || px < 0 || py < 0 || px >= tileSize_
        || py >= tileSize_) {
        return {};
    }
    const int gx = std::clamp(px * cols_ / tileSize_, 0, cols_ - 1);
    const int gy = std::clamp(py * rows_ / tileSize_, 0, rows_ - 1);
    return dataForKey(keyAt(gx, gy));
}

// ---------------------------------------------------------------------------
// TileJSON
// ---------------------------------------------------------------------------

TileJsonInfo parseTileJson(const QByteArray& json)
{
    TileJsonInfo info;
    bool ok = false;
    const QJsonObject root = parseJsonObject(json, &ok);
    if (!ok) return info;
    info.raw = root;
    for (const QJsonValue& tv : root.value(QStringLiteral("tiles")).toArray()) {
        info.tiles.append(tv.toString());
    }
    if (info.tiles.isEmpty()) return info;
    info.minzoom = root.value(QStringLiteral("minzoom")).toInt(0);
    info.maxzoom = root.value(QStringLiteral("maxzoom")).toInt(22);
    info.scheme = root.value(QStringLiteral("scheme")).toString(QStringLiteral("xyz"));
    info.attribution = root.value(QStringLiteral("attribution")).toString();
    info.name = root.value(QStringLiteral("name")).toString();
    info.vectorLayers = root.value(QStringLiteral("vector_layers")).toArray();
    const QJsonArray bounds = root.value(QStringLiteral("bounds")).toArray();
    if (bounds.size() == 4) {
        info.bounds = Extent(bounds.at(0).toDouble(), bounds.at(1).toDouble(),
                             bounds.at(2).toDouble(), bounds.at(3).toDouble());
    }
    info.valid = true;
    return info;
}

QString TileJsonInfo::urlForCoord(const TileCoord& coord) const
{
    if (tiles.isEmpty()) return QString();
    QString url = tiles.first();
    url.replace(QStringLiteral("{z}"), QString::number(coord.z));
    url.replace(QStringLiteral("{x}"), QString::number(coord.x));
    const int y = scheme.compare(QStringLiteral("tms"), Qt::CaseInsensitive) == 0
        ? ((1 << coord.z) - 1 - coord.y) : coord.y;
    url.replace(QStringLiteral("{y}"), QString::number(y));
    return url;
}

// ---------------------------------------------------------------------------
// Zoomify
// ---------------------------------------------------------------------------

ZoomifySource::ZoomifySource(int imageWidth, int imageHeight, int tileSize)
    : imageWidth_(imageWidth), imageHeight_(imageHeight), tileSize_(std::max(1, tileSize))
{
}

int ZoomifySource::maxZoom() const
{
    if (!isValid()) return 0;
    const int maxSide = std::max(imageWidth_, imageHeight_);
    int z = 0;
    int stride = tileSize_;
    while (stride < maxSide) {
        stride *= 2;
        ++z;
    }
    return z;
}

int ZoomifySource::zoomLevels() const
{
    return maxZoom() + 1;
}

int ZoomifySource::levelWidth(int zoom) const
{
    if (!isValid() || zoom < 0) return 0;
    const int scale = 1 << std::max(0, maxZoom() - zoom);
    return std::max(1, (imageWidth_ + scale - 1) / scale);
}

int ZoomifySource::levelHeight(int zoom) const
{
    if (!isValid() || zoom < 0) return 0;
    const int scale = 1 << std::max(0, maxZoom() - zoom);
    return std::max(1, (imageHeight_ + scale - 1) / scale);
}

int ZoomifySource::gridCols(int zoom) const
{
    return std::max(1, (levelWidth(zoom) + tileSize_ - 1) / tileSize_);
}

int ZoomifySource::gridRows(int zoom) const
{
    return std::max(1, (levelHeight(zoom) + tileSize_ - 1) / tileSize_);
}

int ZoomifySource::tileIndex(int zoom, int x, int y) const
{
    int index = 0;
    for (int l = 0; l < zoom; ++l) {
        index += gridCols(l) * gridRows(l);
    }
    return index + y * gridCols(zoom) + x;
}

QString ZoomifySource::tileUrl(const QString& baseUrl, int zoom, int x, int y) const
{
    if (!isValid() || baseUrl.trimmed().isEmpty() || zoom < 0 || zoom > maxZoom()
        || x < 0 || y < 0 || x >= gridCols(zoom) || y >= gridRows(zoom)) {
        return QString();
    }
    const int index = tileIndex(zoom, x, y);
    const int group = index / 256;
    return QStringLiteral("%1/TileGroup%2/%3.jpg").arg(stripTrailingSlash(baseUrl))
        .arg(group).arg(index);
}

// ---------------------------------------------------------------------------
// IIIF
// ---------------------------------------------------------------------------

IiifSource::Info IiifSource::parseInfo(const QByteArray& json, const QString& imageId)
{
    Info info;
    bool ok = false;
    const QJsonObject root = parseJsonObject(json, &ok);
    if (!ok) return info;
    info.width = root.value(QStringLiteral("width")).toInt();
    info.height = root.value(QStringLiteral("height")).toInt();
    info.id = imageId.isEmpty() ? root.value(QStringLiteral("@id")).toString() : imageId;
    if (info.id.isEmpty()) info.id = root.value(QStringLiteral("id")).toString();
    const QJsonValue profileVal = root.value(QStringLiteral("profile"));
    if (profileVal.isString()) info.profile = profileVal.toString();
    else if (profileVal.isObject()) info.profile = profileVal.toObject().value(QStringLiteral("value")).toString();
    for (const QJsonValue& fv : root.value(QStringLiteral("profile")).toArray()) {
        // no-op; formats are separate
    }
    for (const QJsonValue& fv : root.value(QStringLiteral("formats")).toArray()) {
        info.formats.append(fv.toString());
    }
    info.valid = info.width > 0 && info.height > 0;
    return info;
}

QString IiifSource::imageUrl(const QString& baseUrl, const QString& region, const QString& size,
                             double rotation, const QString& quality, const QString& format)
{
    QString base = stripTrailingSlash(baseUrl);
    QString id = region;
    Q_UNUSED(id);
    const QString rot = std::abs(rotation) < 1e-9 ? QStringLiteral("0")
                                                    : QString::number(rotation, 'f', 2);
    return QStringLiteral("%1/%2/%3/%4/%5.%6")
        .arg(base, region, size, rot,
             quality.isEmpty() ? QStringLiteral("default") : quality,
             format.isEmpty() ? QStringLiteral("jpg") : format);
}

QString IiifSource::tileUrl(const QString& baseUrl, int imageWidth, int imageHeight,
                            const TileCoord& coord, int tileSize, const QString& quality,
                            const QString& format)
{
    if (baseUrl.trimmed().isEmpty() || imageWidth <= 0 || imageHeight <= 0 || tileSize <= 0) {
        return QString();
    }
    const int maxZoom = static_cast<int>(std::ceil(std::log2(
        static_cast<double>(std::max(imageWidth, imageHeight)) / tileSize)));
    const int z = std::clamp(coord.z, 0, maxZoom);
    const double scale = std::pow(2.0, maxZoom - z);
    const int colW = static_cast<int>(std::lround(tileSize * scale));
    const int colH = colW;
    const int x0 = coord.x * colW;
    const int y0 = coord.y * colH;
    if (x0 >= imageWidth || y0 >= imageHeight) return QString();
    const int w = std::min(colW, imageWidth - x0);
    const int h = std::min(colH, imageHeight - y0);
    const QString region = QStringLiteral("%1,%2,%3,%4").arg(x0).arg(y0).arg(w).arg(h);
    const QString size = QStringLiteral("%1,%2").arg(w).arg(h);
    // baseUrl includes id path; region/size appended.
    QString base = stripTrailingSlash(baseUrl);
    return imageUrl(base, region, size, 0.0, quality, format);
}

// ---------------------------------------------------------------------------
// Bing
// ---------------------------------------------------------------------------

QString BingMaps::quadkey(int x, int y, int zoom)
{
    QString key;
    for (int z = zoom; z > 0; --z) {
        int digit = 0;
        const int mask = 1 << (z - 1);
        if (x & mask) digit += 1;
        if (y & mask) digit += 2;
        key.append(QString::number(digit));
    }
    return key;
}

QString BingMaps::tileUrl(const QString& imagerySet, int x, int y, int zoom,
                          const QString& key)
{
    if (imagerySet.trimmed().isEmpty() || zoom < 0) return QString();
    const QString qk = quadkey(x, y, zoom);
    QString url = QStringLiteral("https://ecn.t3.tiles.virtualearth.net/tiles/%1%2.jpeg")
                      .arg(imagerySet, qk);
    if (!key.isEmpty()) {
        url += QStringLiteral("?key=%1").arg(QString::fromLatin1(QUrl::toPercentEncoding(key)));
    }
    return url;
}

Extent BingMaps::imageryBounds(const QByteArray& metadataJson)
{
    const QJsonObject root = parseJsonObject(metadataJson);
    const QJsonArray sets = root.value(QStringLiteral("resourceSets")).toArray();
    if (sets.isEmpty()) return Extent::world4326();
    const QJsonArray resources = sets.first().toObject().value(QStringLiteral("resources")).toArray();
    if (resources.isEmpty()) return Extent::world4326();
    const QJsonArray bbox = resources.first().toObject().value(QStringLiteral("bbox")).toArray();
    if (bbox.size() != 4) return Extent::world4326();
    // Bing bbox order: south, west, north, east.
    return Extent(bbox.at(1).toDouble(), bbox.at(0).toDouble(),
                  bbox.at(3).toDouble(), bbox.at(2).toDouble());
}

// ---------------------------------------------------------------------------
// PMTiles
// ---------------------------------------------------------------------------

namespace {

quint64 readBE64(const QByteArray& d, int off)
{
    quint64 v = 0;
    for (int i = 0; i < 8; ++i) v = (v << 8) | static_cast<quint8>(d.at(off + i));
    return v;
}
quint32 readBE32(const QByteArray& d, int off)
{
    quint32 v = 0;
    for (int i = 0; i < 4; ++i) v = (v << 8) | static_cast<quint8>(d.at(off + i));
    return v;
}

quint64 readVarint(const QByteArray& data, int* pos)
{
    quint64 result = 0;
    int shift = 0;
    while (*pos < data.size() && shift <= 63) {
        const quint8 b = static_cast<quint8>(data.at((*pos)++));
        result |= static_cast<quint64>(b & 0x7f) << shift;
        if ((b & 0x80) == 0) break;
        shift += 7;
    }
    return result;
}

} // namespace

QByteArray PmTilesReader::decompress(quint8 method, const QByteArray& input, bool* ok)
{
    if (ok) *ok = true;
    if (method == 0) return input;
    if (method == 1) return gzipDecompress(input, ok);
    if (ok) *ok = false;
    return {};
}

PmTilesReader::Header PmTilesReader::parseHeader(const QByteArray& data)
{
    Header h;
    if (data.size() < 127 || data.left(7) != QByteArrayLiteral("PMTiles")) {
        return h;
    }
    h.version = static_cast<quint8>(data.at(7));
    if (h.version != 3) return h;
    h.rootDirOffset = readBE64(data, 8);
    h.rootDirLength = readBE64(data, 16);
    h.metadataOffset = readBE64(data, 24);
    h.metadataLength = readBE64(data, 32);
    h.leafDirOffset = readBE64(data, 40);
    h.leafDirLength = readBE64(data, 48);
    h.tileDataOffset = readBE64(data, 56);
    h.tileDataLength = readBE64(data, 64);
    h.addressedTiles = readBE64(data, 72);
    h.tileEntries = readBE64(data, 80);
    h.tileContents = readBE64(data, 88);
    h.clustered = static_cast<quint8>(data.at(96)) != 0;
    h.internalCompression = static_cast<quint8>(data.at(97));
    h.tileCompression = static_cast<quint8>(data.at(98));
    h.tileType = static_cast<quint8>(data.at(99));
    h.minZoom = static_cast<quint8>(data.at(100));
    h.maxZoom = static_cast<quint8>(data.at(101));
    h.minLon = static_cast<qint32>(readBE32(data, 102)) / 1e7;
    h.minLat = static_cast<qint32>(readBE32(data, 106)) / 1e7;
    h.maxLon = static_cast<qint32>(readBE32(data, 110)) / 1e7;
    h.maxLat = static_cast<qint32>(readBE32(data, 114)) / 1e7;
    h.valid = true;
    return h;
}

PmTilesReader::Header PmTilesReader::readHeader(const QString& filePath, bool* ok)
{
    if (ok) *ok = false;
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return Header();
    const QByteArray bytes = f.read(127);
    const Header h = parseHeader(bytes);
    if (ok) *ok = h.valid;
    return h;
}

quint64 PmTilesReader::tileId(int z, int x, int y)
{
    if (z <= 0) return 0;
    if (z > 26) return 0;
    quint64 acc = 0;
    for (int tz = 0; tz < z; ++tz) acc += (1ULL << tz) * (1ULL << tz);
    quint64 n = 1ULL << z;
    quint64 rx = 0, ry = 0;
    quint64 d = 0;
    quint64 xx = static_cast<quint64>(x);
    quint64 yy = static_cast<quint64>(y);
    for (quint64 s = n / 2; s > 0; s /= 2) {
        rx = (xx & s) > 0 ? 1 : 0;
        ry = (yy & s) > 0 ? 1 : 0;
        d += s * s * ((3 * rx) ^ ry);
        if (ry == 0) {
            if (rx == 1) {
                xx = n - 1 - xx;
                yy = n - 1 - yy;
            }
            std::swap(xx, yy);
        }
    }
    return acc + d;
}

QByteArray PmTilesReader::readTile(const QString& filePath, const TileCoord& coord,
                                   Header* outHeader, QString* error)
{
    auto fail = [&](const QString& msg) {
        if (error) *error = msg;
        return QByteArray();
    };
    const Header h = readHeader(filePath, nullptr);
    if (outHeader) *outHeader = h;
    if (!h.valid) return fail(QStringLiteral("invalid PMTiles header"));
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return fail(QStringLiteral("cannot open file"));
    if (!f.seek(static_cast<qint64>(h.rootDirOffset))) return fail(QStringLiteral("seek root dir failed"));
    const QByteArray rawDir = f.read(static_cast<qint64>(h.rootDirLength));
    bool decOk = false;
    const QByteArray dir = decompress(h.internalCompression, rawDir, &decOk);
    if (!decOk) return fail(QStringLiteral("root directory decompress failed"));
    int pos = 0;
    const quint64 numEntries = readVarint(dir, &pos);
    quint64 lastId = 0;
    quint64 target = tileId(coord.z, coord.x, coord.y);
    quint64 foundOffset = 0;
    quint64 foundLength = 0;
    bool found = false;
    for (quint64 i = 0; i < numEntries && pos < dir.size(); ++i) {
        const quint64 idDelta = readVarint(dir, &pos);
        const quint64 runLenRaw = readVarint(dir, &pos);
        const quint64 length = readVarint(dir, &pos);
        const quint64 offsetRaw = readVarint(dir, &pos);
        const quint64 entryId = lastId + idDelta;
        lastId = entryId;
        const quint64 runLen = runLenRaw == 0 ? 1 : runLenRaw;
        if (length == 0) {
            // Leaf directory pointer; not resolved in this minimal reader.
            continue;
        }
        if (target >= entryId && target < entryId + runLen) {
            foundOffset = (offsetRaw == 0 ? 0 : offsetRaw - 1) + (target - entryId) * length;
            foundLength = length;
            found = true;
            break;
        }
    }
    if (!found) return fail(QStringLiteral("tile not found"));
    if (!f.seek(static_cast<qint64>(h.tileDataOffset + foundOffset))) {
        return fail(QStringLiteral("seek tile failed"));
    }
    const QByteArray raw = f.read(static_cast<qint64>(foundLength));
    bool tileOk = false;
    const QByteArray tile = decompress(h.tileCompression, raw, &tileOk);
    if (!tileOk) return fail(QStringLiteral("tile decompress failed"));
    if (error) error->clear();
    return tile;
}

QByteArray PmTilesReader::readMetadata(const QString& filePath)
{
    const Header h = readHeader(filePath);
    if (!h.valid || h.metadataLength == 0) return {};
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly) || !f.seek(static_cast<qint64>(h.metadataOffset))) return {};
    const QByteArray raw = f.read(static_cast<qint64>(h.metadataLength));
    bool ok = false;
    const QByteArray out = decompress(h.internalCompression, raw, &ok);
    return ok ? out : QByteArray();
}

} // namespace source
} // namespace maplite
