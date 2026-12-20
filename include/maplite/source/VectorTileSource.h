#pragma once

#include "maplite/core/Types.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/source/MBTilesTileSource.h"
#include "maplite/source/OfflineDirectoryTileSource.h"

#include <QCache>
#include <QHash>
#include <QObject>
#include <QString>
#include <memory>

namespace maplite {
namespace source {

enum class VectorTileFormat {
    Mvt = 0,
    GeoJson = 1
};

class VectorTileSource : public QObject {
    Q_OBJECT
public:
    explicit VectorTileSource(QObject* parent = nullptr);

    void setUrlTemplate(const QString& urlTemplate);
    void setOfflineDirectory(const QString& directory,
                             const QString& pathTemplate = QStringLiteral("{z}/{x}/{y}.mvt"));
    bool setMbtiles(const QString& filePath);

    void setFormat(VectorTileFormat format) { format_ = format; }
    VectorTileFormat format() const { return format_; }

    format::MvtTile getTile(const TileCoord& coord) const;
    bool hasTile(const TileCoord& coord) const;

signals:
    void changed();

private:
    QByteArray loadRaw(const TileCoord& coord) const;

    VectorTileFormat format_ = VectorTileFormat::Mvt;
    QString urlTemplate_;
    std::unique_ptr<OfflineDirectoryTileSource> directory_;
    std::unique_ptr<MBTilesTileSource> mbtiles_;
    mutable QCache<QString, format::MvtTile> cache_;
};

} // namespace source
} // namespace maplite
