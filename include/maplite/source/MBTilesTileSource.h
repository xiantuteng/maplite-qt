#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <QVariantMap>

namespace maplite {
namespace source {

class MBTilesTileSource : public QObject {
    Q_OBJECT
public:
    explicit MBTilesTileSource(QObject* parent = nullptr);
    ~MBTilesTileSource() override;

    bool open(const QString& filePath);
    bool openForWrite(const QString& filePath, const QVariantMap& defaultMetadata = {});
    void close();
    bool isOpen() const { return db_.isOpen(); }
    QString filePath() const { return filePath_; }

    QVariantMap metadata() const { return metadata_; }
    QString format() const { return format_; }
    bool isVector() const;
    int minZoom() const { return minZoom_; }
    int maxZoom() const { return maxZoom_; }
    Extent boundsWgs84() const { return boundsWgs84_; }
    QString projectionCode() const { return projectionCode_; }

    QImage getRasterTile(const TileCoord& xyz) const;
    QByteArray getRawTile(const TileCoord& xyz) const;
    bool hasTile(const TileCoord& xyz) const;

    bool putRawTile(const TileCoord& xyz, const QByteArray& data);
    bool putRasterTile(const TileCoord& xyz, const QImage& image, const char* format = "PNG");

    /** Create a minimal raster MBTiles for tests. */
    static bool createRasterMbtiles(const QString& filePath,
                                    const QVariantMap& metadata,
                                    const QHash<TileCoord, QImage>& tiles);

signals:
    void opened();
    void failed(const QString& error);

private:
    qint64 tmsRow(const TileCoord& xyz) const;
    void loadMetadata();

    QSqlDatabase db_;
    QString connectionName_;
    QString filePath_;
    QVariantMap metadata_;
    QString format_;
    int minZoom_ = 0;
    int maxZoom_ = 0;
    Extent boundsWgs84_;
    QString projectionCode_ = QStringLiteral("EPSG:3857");
};

} // namespace source
} // namespace maplite
