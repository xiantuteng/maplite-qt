#pragma once

#include "maplite/core/Projection.h"
#include "maplite/core/Types.h"

#include <QObject>
#include <QString>
#include <QVariantMap>

namespace maplite {
namespace source {

/** WMS GetCapabilities 解析出的图层信息（REQ-SRC-02）。 */
struct WmsLayerInfo {
    QString name;
    QString title;
    QString abstractText;
    QStringList crs;
    QStringList formats;
    QStringList styles;
    Extent extent;
};

struct WmsCapabilities {
    QString version;
    QVector<WmsLayerInfo> layers;
};

/**
 * 瓦片 WMS 数据源，生成 GetMap URL（对标 OpenLayers TileWMS）。
 * 支持 VERSION 1.1.1（SRS）与 1.3.0（CRS，EPSG:4326 轴序翻转）。
 * 参数名大小写不敏感；与底图 URL 已有查询参数合并而非重复追加。
 */
class TileWMSSource : public QObject {
    Q_OBJECT
public:
    explicit TileWMSSource(QObject* parent = nullptr);

    QString url() const { return url_; }
    void setUrl(const QString& url);

    QVariantMap params() const { return params_; }
    void setParams(const QVariantMap& params);
    void setParam(const QString& key, const QVariant& value);

    QString getTileUrl(const TileCoord& coord, const proj::Projection& projection, int tileSize = 256) const;
    /** 单图像 WMS GetMap URL（整视口一张图，REQ-SRC-02）。 */
    QString getGetMapUrl(const Extent& extent, int widthPx, int heightPx, const QString& crs,
                         const QVariantMap& extraParams = {}) const;
    /** GetLegendGraphic 图例 URL。 */
    QString getLegendGraphicUrl(const QString& layer, const QString& style = QString(),
                                const QString& format = QStringLiteral("image/png"),
                                bool transparent = true) const;
    /** 解析 WMS 1.1.1/1.3.0 GetCapabilities XML（离线 fixture 可用）。 */
    static WmsCapabilities parseCapabilities(const QByteArray& xml);

signals:
    void changed();

private:
    QString url_;
    QVariantMap params_;
};

} // namespace source
} // namespace maplite
