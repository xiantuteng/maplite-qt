#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/TileGrid.h"
#include "maplite/core/Types.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

namespace maplite {
namespace source {

/** WMTS TileMatrix 定义（REQ-SRC-03）。 */
struct WmtsTileMatrix {
    QString identifier;
    int zoom = 0;
    double scaleDenominator = 0.0;
    double topLeftX = 0.0;
    double topLeftY = 0.0;
    double tileWidth = 256.0;
    double tileHeight = 256.0;
    int matrixWidth = 1;
    int matrixHeight = 1;
};

struct WmtsTileMatrixSet {
    QString identifier;
    QString crs;
    Extent extent;
    QVector<WmtsTileMatrix> matrices;
};

struct WmtsLayerInfo {
    QString identifier;
    QString title;
    QStringList formats;
    QStringList styles;
    QString defaultStyle;
    QStringList tileMatrixSetLinks;
    QVariantMap dimensions; // name -> default value
};

struct WmtsCapabilities {
    QString version;
    QVector<WmtsLayerInfo> layers;
    QVector<WmtsTileMatrixSet> tileMatrixSets;
    QVector<WmtsTileMatrixSet> tileMatrixSetList;
    QString getTileUrlTemplate; // KVP endpoint: service URL without params (or with)
    QString resourceUrlTemplate; // RESTful template e.g. .../{TileMatrixSet}/{TileMatrix}/{TileRow}/{TileCol}.png
};

/**
 * WMTS 1.0 数据源/能力文档支持（REQ-SRC-03）：
 * KVP & RESTful URL 生成、GetCapabilities 解析、维度参数、TileMatrix 到 TileGrid 映射。
 */
class TileWMTSSource : public QObject {
    Q_OBJECT
public:
    explicit TileWMTSSource(QObject* parent = nullptr);

    void setUrl(const QString& url);
    QString url() const { return url_; }
    void setCapabilities(const WmtsCapabilities& caps) { caps_ = caps; }
    WmtsCapabilities capabilities() const { return caps_; }
    bool loadCapabilitiesXml(const QByteArray& xml);

    /** KVP GetTile URL。matrixIdentifier 为空时按 z 在 TileMatrixSet 中查找。 */
    QString getKvpTileUrl(const QString& layer, const QString& style, const QString& format,
                          const QString& tileMatrixSet, const TileCoord& tile,
                          const QVariantMap& dimensions = {}) const;
    /** RESTful URL（使用 capabilities.resourceUrlTemplate 或自定义模板占位符）。 */
    QString getRestTileUrl(const QString& layer, const QString& style, const QString& format,
                           const QString& tileMatrixSet, const QString& tileMatrix,
                           int row, int col) const;
    /** 将 capabilities 中的 TileMatrixSet 转为 TileGrid（按 resolutions 升序排列）。 */
    static TileGrid tileGridFor(const WmtsTileMatrixSet& set, double metersPerUnit = 1.0,
                                bool geographic = false);
    static TileCoord coordinateToTile(const WmtsTileMatrixSet& set, int zoom,
                                      const Coordinate& coord);

    static WmtsCapabilities parseCapabilities(const QByteArray& xml);

signals:
    void changed();

private:
    QString url_;
    WmtsCapabilities caps_;
};

} // namespace source
} // namespace maplite
