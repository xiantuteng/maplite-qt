#include "qtopenlayers/source/OfflineDirectoryTileSource.h"
#include "qtopenlayers/core/Projection.h"
#include "qtopenlayers/core/TileGrid.h"
#include "qtopenlayers/source/TileCoord.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <algorithm>

namespace ol {
namespace source {

OfflineDirectoryTileSource::OfflineDirectoryTileSource(QObject* parent)
    : QObject(parent)
{
}

QString OfflineDirectoryTileSource::tilePath(const TileCoord& coord) const
{
    return rootDir_ + QLatin1Char('/') + expandTileUrl(pathTemplate_, coord);
}

bool OfflineDirectoryTileSource::open(const QString& directory,
                                      const QString& pathTemplate,
                                      const QString& projectionCode)
{
    QDir dir(directory);
    if (!dir.exists()) {
        emit failed(QStringLiteral("directory not found"));
        return false;
    }

    rootDir_ = dir.absolutePath();
    pathTemplate_ = pathTemplate;
    projectionCode_ = projectionCode;
    minZoom_ = 99;
    maxZoom_ = -1;
    dataExtent_ = Extent::empty();

    const TileGrid grid = TileGrid::createForProjection(projectionCode_);
    QDirIterator it(rootDir_, QDir::Files, QDirIterator::Subdirectories);
    int found = 0;
    while (it.hasNext()) {
        it.next();
        const QString rel = dir.relativeFilePath(it.filePath());
        // Expect z/x/y.ext style path segments.
        const QStringList parts = QFileInfo(rel).path().split(QLatin1Char('/'),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                                                             Qt::SkipEmptyParts
#else
                                                             QString::SkipEmptyParts
#endif
        );
        QString fileStem = QFileInfo(rel).completeBaseName();
        int z = -1, x = -1, y = -1;
        if (parts.size() >= 2) {
            bool okZ = false, okX = false, okY = false;
            z = parts.at(0).toInt(&okZ);
            x = parts.at(1).toInt(&okX);
            y = fileStem.toInt(&okY);
            if (!(okZ && okX && okY)) {
                continue;
            }
        } else {
            continue;
        }
        minZoom_ = std::min(minZoom_, z);
        maxZoom_ = std::max(maxZoom_, z);
        dataExtent_.expand(grid.tileExtent(TileCoord{z, x, y}));
        ++found;
    }

    if (found == 0) {
        minZoom_ = 0;
        maxZoom_ = 0;
        emit failed(QStringLiteral("no tiles found"));
        return false;
    }

    emit opened();
    return true;
}

bool OfflineDirectoryTileSource::hasTile(const TileCoord& coord) const
{
    return QFileInfo::exists(tilePath(coord));
}

QImage OfflineDirectoryTileSource::getTile(const TileCoord& coord) const
{
    QImage image;
    image.load(tilePath(coord));
    return image;
}

} // namespace source
} // namespace ol
