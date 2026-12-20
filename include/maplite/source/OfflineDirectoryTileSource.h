#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"

#include <QImage>
#include <QObject>
#include <QString>

namespace maplite {
namespace source {

class OfflineDirectoryTileSource : public QObject {
    Q_OBJECT
public:
    explicit OfflineDirectoryTileSource(QObject* parent = nullptr);

    bool open(const QString& directory,
              const QString& pathTemplate = QStringLiteral("{z}/{x}/{y}.png"),
              const QString& projectionCode = QStringLiteral("EPSG:3857"));

    bool isOpen() const { return !rootDir_.isEmpty(); }
    QString rootDir() const { return rootDir_; }
    QString projectionCode() const { return projectionCode_; }
    int minZoom() const { return minZoom_; }
    int maxZoom() const { return maxZoom_; }
    Extent dataExtent() const { return dataExtent_; }

    QImage getTile(const TileCoord& coord) const;
    bool hasTile(const TileCoord& coord) const;

signals:
    void opened();
    void failed(const QString& error);

private:
    QString tilePath(const TileCoord& coord) const;

    QString rootDir_;
    QString pathTemplate_;
    QString projectionCode_ = QStringLiteral("EPSG:3857");
    int minZoom_ = 0;
    int maxZoom_ = 0;
    Extent dataExtent_;
};

} // namespace source
} // namespace maplite
