#pragma once

#include "maplite/feature/Feature.h"
#include "maplite/core/Extent.h"

#include <QByteArray>
#include <QString>
#include <QVariant>
#include <QVector>
#include <memory>

namespace maplite {
namespace format {

struct MvtLayer {
    QString name;
    quint32 extent = 4096;
    QVector<std::shared_ptr<Feature>> features;
};

struct MvtTile {
    QVector<MvtLayer> layers;
};

struct MvtReadOptions {
    /** Geographic extent of the tile in the output projection (default: leave tile coords). */
    Extent tileExtent;
    bool mapToTileExtent = false;
    QString idPrefix;
};

/**
 * Native Mapbox Vector Tile v2.1 codec without protobuf codegen.
 * Supports optional gzip (magic 1f 8b) via zlib.
 */
class MvtFormat {
public:
    MvtTile readTile(const QByteArray& data, const MvtReadOptions& options = {}) const;
    QByteArray writeTile(const MvtTile& tile, bool gzipCompress = false) const;

    /** Convenience: flatten all layers' features. */
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& data,
                                                   const MvtReadOptions& options = {}) const;
};

} // namespace format
} // namespace maplite
