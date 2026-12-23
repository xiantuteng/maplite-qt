#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

namespace maplite {
namespace source {

/** STAC Item（REQ-RAS-04）。 */
struct StacItem {
    QString id;
    Extent bbox;
    QDateTime datetime;
    QString collection;
    QVariantMap properties;
    QHash<QString, QString> assets; // key -> href
};

/** STAC API 搜索/解析。 */
class StacClient {
public:
    static QString searchUrl(const QString& stacApiUrl, const Extent& bbox,
                             const QString& datetimeFrom = QString(),
                             const QString& datetimeTo = QString(),
                             const QStringList& collections = {},
                             int limit = 10);
    static QVector<StacItem> parseSearch(const QByteArray& json);
    /** 按资产 key/角色查找 href。 */
    static QString assetHref(const StacItem& item, const QString& assetKey);
};

/** Sentinel Hub / 远程影像处理 API 辅助。 */
class SentinelHubClient {
public:
    static QString processUrl(const QString& baseUrl = QStringLiteral("https://services.sentinel-hub.com"));
    static QByteArray buildProcessBody(const Extent& bounds, int width, int height,
                                       const QString& evalscript,
                                       const QString& fromISO, const QString& toISO,
                                       const QString& dataType = QStringLiteral("sentinel-2-l2a"),
                                       const QString& outputFormat = QStringLiteral("image/png"));
    static QList<QPair<QByteArray, QByteArray>> authHeaders(const QByteArray& accessToken);
};

/** 时序/日期参数化影像辅助（REQ-RAS-04）。 */
class TimeSeriesImagery {
public:
    /** 替换模板中的 {date}（YYYY-MM-DD）、{time}（ISO8601 UTC）与 {timestamp}。 */
    static QString datedUrl(const QString& urlTemplate, const TileCoord& coord,
                            const QDate& date);
    /** 多期影像叠加：pick 最新非空影像；average 平均；latest 返回最新。 */
    enum class MosaicMode { Latest, Average };
    static QImage mosaic(const QVector<QPair<QDateTime, QImage>>& images,
                         MosaicMode mode = MosaicMode::Latest);
};

} // namespace source
} // namespace maplite
