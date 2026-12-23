#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/TileGrid.h"
#include "maplite/feature/Feature.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>
#include <memory>

namespace maplite {
namespace source {

// ---------------------------------------------------------------------------
// ArcGIS REST (REQ-SRC-04 / SRC-06)
// ---------------------------------------------------------------------------
class ArcGisRestSource {
public:
    static TileGrid tileGridFromMetadata(const QByteArray& metadataJson, bool* ok = nullptr);
    static QString tileUrl(const QString& serviceUrl, const TileCoord& coord);
    static QString exportImageUrl(const QString& imageServiceUrl, const Extent& extent,
                                  int widthPx, int heightPx,
                                  const QString& imageSR = QStringLiteral("3857"),
                                  const QString& format = QStringLiteral("png"),
                                  const QVariantMap& extra = {});
    static QString featureQueryUrl(const QString& featureServiceUrl, int layerId,
                                   const QVariantMap& params);
    static QString applyEditsUrl(const QString& featureServiceUrl, int layerId);
    static QVector<std::shared_ptr<Feature>> parseQueryResponse(
        const QByteArray& json,
        const QString& dataProjection = QStringLiteral("EPSG:4326"),
        const QString& featureProjection = QStringLiteral("EPSG:3857"));
    static QJsonObject buildApplyEditsBody(const QVector<std::shared_ptr<Feature>>& adds,
                                           const QVector<std::shared_ptr<Feature>>& updates,
                                           const QVector<QJsonObject>& deletes);
    static bool parseError(const QByteArray& json, QString* error = nullptr);
};

// ---------------------------------------------------------------------------
// WFS (REQ-SRC-06)
// ---------------------------------------------------------------------------
class WfsSource {
public:
    static QString getFeatureUrl(const QString& baseUrl, const QString& typeNames,
                                 const QString& version = QStringLiteral("2.0.0"),
                                 const Extent* bbox = nullptr,
                                 const QString& srsName = QStringLiteral("EPSG:4326"),
                                 int count = 1000, int startIndex = 0,
                                 const QString& outputFormat = QStringLiteral("application/json"));
    static QVector<std::shared_ptr<Feature>> parseGeoJson(
        const QByteArray& data,
        const QString& dataProjection = QStringLiteral("EPSG:4326"),
        const QString& featureProjection = QStringLiteral("EPSG:3857"));
};

// ---------------------------------------------------------------------------
// UTFGrid (REQ-SRC-07)
// ---------------------------------------------------------------------------
class UtfGrid {
public:
    static UtfGrid parse(const QByteArray& json, int tileSize = 256);
    bool isValid() const { return !keys_.isEmpty(); }
    int cols() const { return cols_; }
    int rows() const { return rows_; }
    int tileSize() const { return tileSize_; }
    /** 网格索引 (x,y) 下的 key；越界或空单元返回空字符串。 */
    QString keyAt(int x, int y) const;
    QVariantMap dataForKey(const QString& key) const;
    /** 像素坐标（相对瓦片左上角）查询属性；空单元返回空 map。 */
    QVariantMap queryAtPixel(int px, int py) const;

private:
    int cols_ = 0;
    int rows_ = 0;
    int tileSize_ = 256;
    QVector<int> cells_;       // key index, -1 empty
    QStringList keys_;
    QJsonObject data_;
};

// ---------------------------------------------------------------------------
// TileJSON (REQ-SRC-05)
// ---------------------------------------------------------------------------
struct TileJsonInfo {
    bool valid = false;
    QStringList tiles;
    int minzoom = 0;
    int maxzoom = 22;
    Extent bounds = Extent::world4326();
    QString scheme = QStringLiteral("xyz");
    QString attribution;
    QJsonArray vectorLayers;
    QString name;
    QJsonObject raw;
    QString urlForCoord(const TileCoord& coord) const;
};
TileJsonInfo parseTileJson(const QByteArray& json);

// ---------------------------------------------------------------------------
// Zoomify / IIIF / Bing (REQ-SRC-05)
// ---------------------------------------------------------------------------
class ZoomifySource {
public:
    ZoomifySource() = default;
    ZoomifySource(int imageWidth, int imageHeight, int tileSize = 256);
    bool isValid() const { return imageWidth_ > 0 && imageHeight_ > 0; }
    int imageWidth() const { return imageWidth_; }
    int imageHeight() const { return imageHeight_; }
    int zoomLevels() const;
    int maxZoom() const;
    int levelWidth(int zoom) const;
    int levelHeight(int zoom) const;
    int gridCols(int zoom) const;
    int gridRows(int zoom) const;
    /** Zoomify 全局 tileIndex（跨层级累计）。 */
    int tileIndex(int zoom, int x, int y) const;
    QString tileUrl(const QString& baseUrl, int zoom, int x, int y) const;

private:
    int imageWidth_ = 0;
    int imageHeight_ = 0;
    int tileSize_ = 256;
};

class IiifSource {
public:
    struct Info {
        bool valid = false;
        int width = 0;
        int height = 0;
        QString id;
        QString profile;
        QStringList formats;
        int maxWidth = 0;
        int maxHeight = 0;
    };
    static Info parseInfo(const QByteArray& json, const QString& imageId = QString());
    static QString imageUrl(const QString& baseUrl, const QString& region, const QString& size,
                            double rotation, const QString& quality = QStringLiteral("default"),
                            const QString& format = QStringLiteral("jpg"));
    /** 按 IIIF Image API 瓦片网格生成瓦片 URL（tileSize 默认 256）。 */
    static QString tileUrl(const QString& baseUrl, int imageWidth, int imageHeight,
                           const TileCoord& coord, int tileSize = 256,
                           const QString& quality = QStringLiteral("default"),
                           const QString& format = QStringLiteral("jpg"));
};

class BingMaps {
public:
    static QString quadkey(int x, int y, int zoom);
    static QString tileUrl(const QString& imagerySet, int x, int y, int zoom,
                           const QString& key = QString());
    static Extent imageryBounds(const QByteArray& metadataJson);
};

// ---------------------------------------------------------------------------
// PMTiles (REQ-SRC-05)
// ---------------------------------------------------------------------------
class PmTilesReader {
public:
    struct Header {
        bool valid = false;
        int version = 0;
        quint64 rootDirOffset = 0;
        quint64 rootDirLength = 0;
        quint64 metadataOffset = 0;
        quint64 metadataLength = 0;
        quint64 leafDirOffset = 0;
        quint64 leafDirLength = 0;
        quint64 tileDataOffset = 0;
        quint64 tileDataLength = 0;
        quint64 addressedTiles = 0;
        quint64 tileEntries = 0;
        quint64 tileContents = 0;
        bool clustered = false;
        quint8 internalCompression = 0;
        quint8 tileCompression = 0;
        quint8 tileType = 0;
        int minZoom = 0;
        int maxZoom = 0;
        double minLon = -180.0;
        double minLat = -85.0;
        double maxLon = 180.0;
        double maxLat = 85.0;
    };
    // Internal compression: 0 none, 1 gzip, 2 brotli (unsupported), 3 zstd (unsupported)
    // Tile compression/type follow PMTiles v3 spec.

    static Header parseHeader(const QByteArray& data);
    static Header readHeader(const QString& filePath, bool* ok = nullptr);
    static quint64 tileId(int z, int x, int y);
    /** 读取指定瓦片数据；失败返回空字节并填充 error。 */
    static QByteArray readTile(const QString& filePath, const TileCoord& coord,
                               Header* outHeader = nullptr, QString* error = nullptr);
    /** 读取 metadata JSON（内部压缩支持 gzip/none）。 */
    static QByteArray readMetadata(const QString& filePath);

private:
    static QByteArray decompress(quint8 method, const QByteArray& input, bool* ok);
};

} // namespace source
} // namespace maplite
