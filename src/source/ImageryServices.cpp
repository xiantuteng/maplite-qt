#include "maplite/source/ImageryServices.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>
#include <QUrlQuery>

namespace maplite {
namespace source {

QString StacClient::searchUrl(const QString& stacApiUrl, const Extent& bbox,
                              const QString& datetimeFrom, const QString& datetimeTo,
                              const QStringList& collections, int limit)
{
    if (stacApiUrl.trimmed().isEmpty() || !bbox.isValid()) return QString();
    QString base = stacApiUrl.trimmed();
    while (base.endsWith(QLatin1Char('/'))) base.chop(1);
    if (!base.toLower().endsWith(QStringLiteral("/search"))) base += QStringLiteral("/search");
    QUrl url(base);
    QUrlQuery q(url);
    q.addQueryItem(QStringLiteral("bbox"),
                   QStringLiteral("%1,%2,%3,%4").arg(bbox.minX, 0, 'g', 15)
                       .arg(bbox.minY, 0, 'g', 15).arg(bbox.maxX, 0, 'g', 15)
                       .arg(bbox.maxY, 0, 'g', 15));
    if (!datetimeFrom.isEmpty() || !datetimeTo.isEmpty()) {
        q.addQueryItem(QStringLiteral("datetime"),
                       datetimeFrom + QLatin1Char('/') + datetimeTo);
    }
    if (!collections.isEmpty()) {
        q.addQueryItem(QStringLiteral("collections"), collections.join(QLatin1Char(',')));
    }
    if (limit > 0) q.addQueryItem(QStringLiteral("limit"), QString::number(limit));
    url.setQuery(q);
    return url.toString(QUrl::FullyEncoded);
}

QVector<StacItem> StacClient::parseSearch(const QByteArray& json)
{
    QVector<StacItem> out;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return out;
    const QJsonArray features = doc.object().value(QStringLiteral("features")).toArray();
    for (const QJsonValue& fv : features) {
        const QJsonObject fo = fv.toObject();
        StacItem item;
        item.id = fo.value(QStringLiteral("id")).toString();
        const QJsonArray bbox = fo.value(QStringLiteral("bbox")).toArray();
        if (bbox.size() >= 4) {
            item.bbox = Extent(bbox.at(0).toDouble(), bbox.at(1).toDouble(),
                               bbox.at(2).toDouble(), bbox.at(3).toDouble());
        }
        const QJsonObject props = fo.value(QStringLiteral("properties")).toObject();
        item.properties = props.toVariantMap();
        item.datetime = QDateTime::fromString(props.value(QStringLiteral("datetime")).toString(),
                                              Qt::ISODate);
        item.collection = fo.value(QStringLiteral("collection")).toString();
        const QJsonObject assets = fo.value(QStringLiteral("assets")).toObject();
        for (auto it = assets.constBegin(); it != assets.constEnd(); ++it) {
            const QString href = it.value().toObject().value(QStringLiteral("href")).toString();
            if (!href.isEmpty()) item.assets.insert(it.key(), href);
        }
        out.append(item);
    }
    return out;
}

QString StacClient::assetHref(const StacItem& item, const QString& assetKey)
{
    if (item.assets.contains(assetKey)) return item.assets.value(assetKey);
    return QString();
}

QString SentinelHubClient::processUrl(const QString& baseUrl)
{
    QString base = baseUrl.trimmed();
    if (base.isEmpty()) base = QStringLiteral("https://services.sentinel-hub.com");
    while (base.endsWith(QLatin1Char('/'))) base.chop(1);
    if (base.endsWith(QStringLiteral("/process"))) return base;
    return base + QStringLiteral("/api/v1/process");
}

QByteArray SentinelHubClient::buildProcessBody(const Extent& bounds, int width, int height,
                                               const QString& evalscript,
                                               const QString& fromISO, const QString& toISO,
                                               const QString& dataType,
                                               const QString& outputFormat)
{
    QJsonObject root;
    root.insert(QStringLiteral("evalscript"), evalscript);
    QJsonObject input;
    QJsonObject boundsObj;
    boundsObj.insert(QStringLiteral("bbox"), QJsonArray{bounds.minX, bounds.minY,
                                                         bounds.maxX, bounds.maxY});
    QJsonObject props;
    props.insert(QStringLiteral("crs"), QStringLiteral("http://www.opengis.net/def/crs/EPSG/0/3857"));
    boundsObj.insert(QStringLiteral("properties"), props);
    input.insert(QStringLiteral("bounds"), boundsObj);
    QJsonObject dataObj;
    dataObj.insert(QStringLiteral("type"), dataType);
    QJsonObject timeRange;
    timeRange.insert(QStringLiteral("from"), fromISO);
    timeRange.insert(QStringLiteral("to"), toISO);
    QJsonObject dataFilter;
    dataFilter.insert(QStringLiteral("timeRange"), timeRange);
    dataObj.insert(QStringLiteral("dataFilter"), dataFilter);
    input.insert(QStringLiteral("data"), QJsonArray{dataObj});
    root.insert(QStringLiteral("input"), input);
    QJsonObject output;
    output.insert(QStringLiteral("width"), width);
    output.insert(QStringLiteral("height"), height);
    QJsonObject format;
    format.insert(QStringLiteral("type"), outputFormat);
    QJsonObject response;
    response.insert(QStringLiteral("identifier"), QStringLiteral("default"));
    response.insert(QStringLiteral("format"), format);
    output.insert(QStringLiteral("responses"), QJsonArray{response});
    root.insert(QStringLiteral("output"), output);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QList<QPair<QByteArray, QByteArray>> SentinelHubClient::authHeaders(const QByteArray& accessToken)
{
    QList<QPair<QByteArray, QByteArray>> headers;
    if (!accessToken.isEmpty()) {
        headers.append({QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer ") + accessToken});
    }
    return headers;
}

QString TimeSeriesImagery::datedUrl(const QString& urlTemplate, const TileCoord& coord,
                                    const QDate& date)
{
    if (urlTemplate.trimmed().isEmpty()) return QString();
    QString url = urlTemplate;
    url.replace(QStringLiteral("{z}"), QString::number(coord.z));
    url.replace(QStringLiteral("{x}"), QString::number(coord.x));
    url.replace(QStringLiteral("{y}"), QString::number(coord.y));
    const QString iso = QDateTime(date, QTime(0, 0), Qt::UTC).toString(Qt::ISODate);
    url.replace(QStringLiteral("{date}"), date.toString(QStringLiteral("yyyy-MM-dd")));
    url.replace(QStringLiteral("{time}"), iso);
    url.replace(QStringLiteral("{timestamp}"), QString::number(
        QDateTime(date, QTime(0, 0), Qt::UTC).toSecsSinceEpoch()));
    return url;
}

QImage TimeSeriesImagery::mosaic(const QVector<QPair<QDateTime, QImage>>& images, MosaicMode mode)
{
    if (images.isEmpty()) return QImage();
    QVector<QPair<QDateTime, QImage>> valid;
    for (const auto& e : images) {
        if (!e.second.isNull()) valid.append(e);
    }
    if (valid.isEmpty()) return QImage();
    std::stable_sort(valid.begin(), valid.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    if (mode == MosaicMode::Latest) return valid.last().second;
    const QSize size = valid.last().second.size();
    QImage out(size, QImage::Format_ARGB32);
    int count = 0;
    QVector<float> r(size.width() * size.height(), 0.f);
    QVector<float> g(r.size(), 0.f), b(r.size(), 0.f), a(r.size(), 0.f);
    for (const auto& e : valid) {
        if (e.second.size() != size) continue;
        const QImage img = e.second.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < size.height(); ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            for (int x = 0; x < size.width(); ++x) {
                const int idx = y * size.width() + x;
                r[idx] += qRed(line[x]); g[idx] += qGreen(line[x]);
                b[idx] += qBlue(line[x]); a[idx] += qAlpha(line[x]);
            }
        }
        ++count;
    }
    if (count == 0) return valid.last().second;
    for (int y = 0; y < size.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < size.width(); ++x) {
            const int idx = y * size.width() + x;
            line[x] = qRgba(static_cast<int>(r[idx] / count), static_cast<int>(g[idx] / count),
                            static_cast<int>(b[idx] / count), static_cast<int>(a[idx] / count));
        }
    }
    return out;
}

} // namespace source
} // namespace maplite
