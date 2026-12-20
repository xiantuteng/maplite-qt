#include "maplite/source/TileWMSSource.h"
#include "maplite/core/TileGrid.h"

#include <QList>
#include <QPair>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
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
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}

} // namespace source
} // namespace maplite
