#include "maplite/source/TileWMSSource.h"
#include "maplite/core/TileGrid.h"

#include <QList>
#include <QPair>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QVariant>
#include <QXmlStreamReader>
#include <cmath>

namespace maplite {
namespace source {
namespace {

QString paramString(const QVariantMap& params, const QString& key, const QString& fallback)
{
    const auto it = params.constFind(key);
    if (it == params.cend() || !it.value().isValid()) {
        // Case-insensitive lookup
        for (auto jt = params.cbegin(); jt != params.cend(); ++jt) {
            if (jt.key().compare(key, Qt::CaseInsensitive) == 0) {
                return jt.value().toString();
            }
        }
        return fallback;
    }
    return it.value().toString();
}

bool isGeographic4326(const QString& code)
{
    const QString c = code.trimmed().toUpper();
    return c == QLatin1String("EPSG:4326") || c == QLatin1String("CRS:84")
        || c == QLatin1String("WGS84");
}

TileGrid gridFor(const proj::Projection& projection, int tileSize)
{
    TileGrid grid = projection.tileGrid();
    if (grid.resolutions().isEmpty() || grid.tileSize() != tileSize) {
        grid = TileGrid::createForProjection(projection.code(), 22, tileSize);
        if (projection.isValid() && projection.tileGrid().resolutions().isEmpty() == false
            && tileSize != projection.tileGrid().tileSize()) {
            const TileGrid base = projection.tileGrid();
            QVector<double> resolutions;
            const double scale = static_cast<double>(base.tileSize()) / static_cast<double>(std::max(1, tileSize));
            for (double r : base.resolutions()) {
                resolutions.push_back(r * scale);
            }
            grid = TileGrid(base.extent(), base.origin(), resolutions, tileSize);
        }
    }
    return grid;
}

QString formatBbox(double a, double b, double c, double d)
{
    return QStringLiteral("%1,%2,%3,%4")
        .arg(a, 0, 'g', 16)
        .arg(b, 0, 'g', 16)
        .arg(c, 0, 'g', 16)
        .arg(d, 0, 'g', 16);
}

} // namespace

TileWMSSource::TileWMSSource(QObject* parent)
    : QObject(parent)
{
    params_.insert(QStringLiteral("LAYERS"), QString());
    params_.insert(QStringLiteral("STYLES"), QString());
    params_.insert(QStringLiteral("FORMAT"), QStringLiteral("image/png"));
    params_.insert(QStringLiteral("TRANSPARENT"), QStringLiteral("TRUE"));
    params_.insert(QStringLiteral("VERSION"), QStringLiteral("1.3.0"));
}

void TileWMSSource::setUrl(const QString& url)
{
    if (url_ == url) {
        return;
    }
    url_ = url;
    emit changed();
}

namespace {

bool paramsContainCI(const QVariantMap& params, const QString& key)
{
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        if (it.key().compare(key, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

void removeParamCI(QVariantMap& params, const QString& key)
{
    const QStringList keys = params.keys();
    for (const QString& existing : keys) {
        if (existing.compare(key, Qt::CaseInsensitive) == 0) {
            params.remove(existing);
        }
    }
}

void upsertQueryItemCI(QUrlQuery& query, const QString& key, const QString& value)
{
    const auto items = query.queryItems(QUrl::FullyDecoded);
    QList<QPair<QString, QString>> kept;
    kept.reserve(items.size());
    for (const auto& item : items) {
        if (item.first.compare(key, Qt::CaseInsensitive) != 0) {
            kept.push_back(item);
        }
    }
    query.clear();
    query.setQueryItems(kept);
    query.addQueryItem(key, value);
}

} // namespace

void TileWMSSource::setParams(const QVariantMap& params)
{
    params_ = params;
    if (!paramsContainCI(params_, QStringLiteral("VERSION"))) {
        params_.insert(QStringLiteral("VERSION"), QStringLiteral("1.3.0"));
    }
    emit changed();
}

void TileWMSSource::setParam(const QString& key, const QVariant& value)
{
    removeParamCI(params_, key);
    params_.insert(key, value);
    emit changed();
}

QString TileWMSSource::getTileUrl(const TileCoord& coord,
                                  const proj::Projection& projection,
                                  int tileSize) const
{
    if (url_.isEmpty() || tileSize <= 0) {
        return QString();
    }
    const TileGrid grid = gridFor(projection, tileSize);
    const Extent bbox = grid.tileExtent(coord);
    if (!bbox.isValid()) {
        return QString();
    }

    const QString version = paramString(params_, QStringLiteral("VERSION"), QStringLiteral("1.3.0"));
    const bool v13 = version.startsWith(QStringLiteral("1.3"));
    const QString srs = projection.code().isEmpty() ? QStringLiteral("EPSG:3857") : projection.code();

    QUrl url(url_);
    QUrlQuery query(url);
    upsertQueryItemCI(query, QStringLiteral("SERVICE"), QStringLiteral("WMS"));
    upsertQueryItemCI(query, QStringLiteral("VERSION"), version);
    upsertQueryItemCI(query, QStringLiteral("REQUEST"), QStringLiteral("GetMap"));
    upsertQueryItemCI(query, QStringLiteral("LAYERS"), paramString(params_, QStringLiteral("LAYERS"), QString()));
    upsertQueryItemCI(query, QStringLiteral("STYLES"), paramString(params_, QStringLiteral("STYLES"), QString()));
    upsertQueryItemCI(query, QStringLiteral("FORMAT"),
                      paramString(params_, QStringLiteral("FORMAT"), QStringLiteral("image/png")));
    const QString transparent = paramString(params_, QStringLiteral("TRANSPARENT"), QStringLiteral("TRUE"));
    upsertQueryItemCI(query, QStringLiteral("TRANSPARENT"), transparent);
    upsertQueryItemCI(query, QStringLiteral("WIDTH"), QString::number(tileSize));
    upsertQueryItemCI(query, QStringLiteral("HEIGHT"), QString::number(tileSize));
    if (v13) {
        upsertQueryItemCI(query, QStringLiteral("CRS"), srs);
        // 1.3.0 使用 CRS，去掉底图 URL 里残留的 SRS，避免重复语义参数。
        const auto items = query.queryItems(QUrl::FullyDecoded);
        QList<QPair<QString, QString>> kept;
        for (const auto& item : items) {
            if (item.first.compare(QStringLiteral("SRS"), Qt::CaseInsensitive) != 0) {
                kept.push_back(item);
            }
        }
        query.clear();
        query.setQueryItems(kept);
    } else {
        upsertQueryItemCI(query, QStringLiteral("SRS"), srs);
        const auto items = query.queryItems(QUrl::FullyDecoded);
        QList<QPair<QString, QString>> kept;
        for (const auto& item : items) {
            if (item.first.compare(QStringLiteral("CRS"), Qt::CaseInsensitive) != 0) {
                kept.push_back(item);
            }
        }
        query.clear();
        query.setQueryItems(kept);
    }

    QString bboxStr;
    if (v13 && isGeographic4326(srs) && srs.compare(QStringLiteral("CRS:84"), Qt::CaseInsensitive) != 0) {
        // WMS 1.3.0 EPSG:4326 uses lat/lon axis order.
        bboxStr = formatBbox(bbox.minY, bbox.minX, bbox.maxY, bbox.maxX);
    } else {
        bboxStr = formatBbox(bbox.minX, bbox.minY, bbox.maxX, bbox.maxY);
    }
    upsertQueryItemCI(query, QStringLiteral("BBOX"), bboxStr);

    static const QStringList kHandled = {
        QStringLiteral("SERVICE"), QStringLiteral("VERSION"), QStringLiteral("REQUEST"),
        QStringLiteral("LAYERS"), QStringLiteral("STYLES"), QStringLiteral("FORMAT"),
        QStringLiteral("TRANSPARENT"), QStringLiteral("WIDTH"), QStringLiteral("HEIGHT"),
        QStringLiteral("SRS"), QStringLiteral("CRS"), QStringLiteral("BBOX")};
    for (auto it = params_.cbegin(); it != params_.cend(); ++it) {
        bool handled = false;
        for (const QString& h : kHandled) {
            if (it.key().compare(h, Qt::CaseInsensitive) == 0) {
                handled = true;
                break;
            }
        }
        if (!handled && it.value().isValid()) {
            upsertQueryItemCI(query, it.key(), it.value().toString());
        }
    }
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

QString TileWMSSource::getGetMapUrl(const Extent& extent, int widthPx, int heightPx,
                                    const QString& crs, const QVariantMap& extraParams) const
{
    if (url_.isEmpty() || !extent.isValid() || widthPx <= 0 || heightPx <= 0) {
        return QString();
    }
    const QString version = paramString(extraParams.isEmpty() ? params_ : extraParams,
                                        QStringLiteral("VERSION"), QStringLiteral("1.3.0"));
    const bool v13 = version.startsWith(QStringLiteral("1.3"));
    const QString crsCode = crs.trimmed().isEmpty() ? QStringLiteral("EPSG:3857") : crs.trimmed();
    QUrl url(url_);
    QUrlQuery query(url);
    upsertQueryItemCI(query, QStringLiteral("SERVICE"), QStringLiteral("WMS"));
    upsertQueryItemCI(query, QStringLiteral("VERSION"), version);
    upsertQueryItemCI(query, QStringLiteral("REQUEST"), QStringLiteral("GetMap"));
    upsertQueryItemCI(query, QStringLiteral("LAYERS"),
                      paramString(params_, QStringLiteral("LAYERS"), QString()));
    upsertQueryItemCI(query, QStringLiteral("STYLES"),
                      paramString(params_, QStringLiteral("STYLES"), QString()));
    upsertQueryItemCI(query, QStringLiteral("FORMAT"),
                      paramString(params_, QStringLiteral("FORMAT"), QStringLiteral("image/png")));
    upsertQueryItemCI(query, QStringLiteral("TRANSPARENT"),
                      paramString(params_, QStringLiteral("TRANSPARENT"), QStringLiteral("TRUE")));
    upsertQueryItemCI(query, QStringLiteral("WIDTH"), QString::number(widthPx));
    upsertQueryItemCI(query, QStringLiteral("HEIGHT"), QString::number(heightPx));
    if (v13) {
        upsertQueryItemCI(query, QStringLiteral("CRS"), crsCode);
    } else {
        upsertQueryItemCI(query, QStringLiteral("SRS"), crsCode);
    }
    QString bbox;
    if (v13 && isGeographic4326(crsCode)) {
        bbox = formatBbox(extent.minY, extent.minX, extent.maxY, extent.maxX);
    } else {
        bbox = formatBbox(extent.minX, extent.minY, extent.maxX, extent.maxY);
    }
    upsertQueryItemCI(query, QStringLiteral("BBOX"), bbox);
    QVariantMap merged = params_;
    for (auto it = extraParams.cbegin(); it != extraParams.cend(); ++it) {
        merged.insert(it.key(), it.value());
    }
    static const QStringList kHandled = {
        QStringLiteral("SERVICE"), QStringLiteral("VERSION"), QStringLiteral("REQUEST"),
        QStringLiteral("LAYERS"), QStringLiteral("STYLES"), QStringLiteral("FORMAT"),
        QStringLiteral("TRANSPARENT"), QStringLiteral("WIDTH"), QStringLiteral("HEIGHT"),
        QStringLiteral("SRS"), QStringLiteral("CRS"), QStringLiteral("BBOX")};
    for (auto it = merged.cbegin(); it != merged.cend(); ++it) {
        bool handled = false;
        for (const QString& h : kHandled) {
            if (it.key().compare(h, Qt::CaseInsensitive) == 0) {
                handled = true;
                break;
            }
        }
        if (!handled && it.value().isValid()) {
            upsertQueryItemCI(query, it.key(), it.value().toString());
        }
    }
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

QString TileWMSSource::getLegendGraphicUrl(const QString& layer, const QString& style,
                                           const QString& format, bool transparent) const
{
    if (url_.isEmpty()) {
        return QString();
    }
    QUrl url(url_);
    QUrlQuery query(url);
    upsertQueryItemCI(query, QStringLiteral("SERVICE"), QStringLiteral("WMS"));
    upsertQueryItemCI(query, QStringLiteral("REQUEST"), QStringLiteral("GetLegendGraphic"));
    upsertQueryItemCI(query, QStringLiteral("VERSION"),
                      paramString(params_, QStringLiteral("VERSION"), QStringLiteral("1.3.0")));
    upsertQueryItemCI(query, QStringLiteral("FORMAT"), format);
    upsertQueryItemCI(query, QStringLiteral("LAYER"), layer);
    if (!style.isEmpty()) {
        upsertQueryItemCI(query, QStringLiteral("STYLE"), style);
    }
    upsertQueryItemCI(query, QStringLiteral("TRANSPARENT"), transparent ? QStringLiteral("TRUE")
                                                                         : QStringLiteral("FALSE"));
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

WmsCapabilities TileWMSSource::parseCapabilities(const QByteArray& xml)
{
    WmsCapabilities caps;
    QXmlStreamReader reader(xml);
    WmsLayerInfo* current = nullptr;
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isEndElement() && reader.name() == QLatin1String("Layer")) {
            current = nullptr;
            continue;
        }
        if (!reader.isStartElement()) {
            continue;
        }
        const QString tag = reader.name().toString();
        if (tag == QLatin1String("WMS_Capabilities") || tag == QLatin1String("WMT_MS_Capabilities")) {
            caps.version = reader.attributes().value(QStringLiteral("version")).toString();
        } else if (tag == QLatin1String("Layer")) {
            WmsLayerInfo info;
            info.name = reader.attributes().value(QStringLiteral("name")).toString();
            info.title = reader.attributes().value(QStringLiteral("title")).toString();
            caps.layers.append(info);
            current = &caps.layers.last();
        } else if (current) {
            if (tag == QLatin1String("Name")) {
                const QString name = reader.readElementText().trimmed();
                if (current->name.isEmpty()) current->name = name;
            } else if (tag == QLatin1String("Title")) {
                if (current->title.isEmpty()) current->title = reader.readElementText().trimmed();
            } else if (tag == QLatin1String("Abstract")) {
                current->abstractText = reader.readElementText().trimmed();
            } else if (tag == QLatin1String("CRS") || tag == QLatin1String("SRS")) {
                const QString c = reader.readElementText().trimmed();
                if (!c.isEmpty() && !current->crs.contains(c)) current->crs.append(c);
            } else if (tag == QLatin1String("Format")) {
                const QString f = reader.readElementText().trimmed();
                if (!f.isEmpty() && !current->formats.contains(f)) current->formats.append(f);
            } else if (tag == QLatin1String("Style")) {
                // Style name is nested; record on Name if within Style via simple heuristic later.
                while (reader.readNextStartElement()) {
                    if (reader.name() == QLatin1String("Name")) {
                        const QString sname = reader.readElementText().trimmed();
                        if (!sname.isEmpty() && !current->styles.contains(sname)) {
                            current->styles.append(sname);
                        }
                    } else {
                        reader.skipCurrentElement();
                    }
                }
            } else if (tag == QLatin1String("EX_GeographicBoundingBox")
                       || tag == QLatin1String("LatLonBoundingBox")) {
                double west = 0, east = 0, south = 0, north = 0;
                if (tag == QLatin1String("LatLonBoundingBox")) {
                    west = reader.attributes().value(QStringLiteral("minx")).toDouble();
                    east = reader.attributes().value(QStringLiteral("maxx")).toDouble();
                    south = reader.attributes().value(QStringLiteral("miny")).toDouble();
                    north = reader.attributes().value(QStringLiteral("maxy")).toDouble();
                } else {
                    while (reader.readNextStartElement()) {
                        const QString t = reader.name().toString();
                        const double v = reader.readElementText().toDouble();
                        if (t == QLatin1String("westBoundLongitude")) west = v;
                        else if (t == QLatin1String("eastBoundLongitude")) east = v;
                        else if (t == QLatin1String("southBoundLatitude")) south = v;
                        else if (t == QLatin1String("northBoundLatitude")) north = v;
                    }
                }
                if (west < east && south < north) {
                    current->extent = Extent(west, south, east, north);
                }
            }
        }
    }
    if (!caps.version.isEmpty() && caps.version.startsWith(QStringLiteral("1.3"))) {
        // fallthrough
    }
    return caps;
}

} // namespace source
} // namespace maplite
