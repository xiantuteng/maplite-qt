#pragma once

#include "maplite/feature/Feature.h"

#include <QByteArray>
#include <QString>
#include <QVector>
#include <memory>

namespace maplite {
namespace format {

struct GeoJsonReadOptions {
    /** Source CRS of GeoJSON coordinates (default EPSG:4326). */
    QString dataProjection = QStringLiteral("EPSG:4326");
    /** Target map projection (default EPSG:3857). Empty = keep data projection. */
    QString featureProjection = QStringLiteral("EPSG:3857");
};

class GeoJsonFormat {
public:
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& json,
                                                   const GeoJsonReadOptions& options = {}) const;
    QVector<std::shared_ptr<Feature>> readFeatures(const QString& json,
                                                   const GeoJsonReadOptions& options = {}) const;

    QByteArray writeFeatures(const QVector<std::shared_ptr<Feature>>& features,
                             const GeoJsonReadOptions& options = {}) const;

    std::shared_ptr<geom::Geometry> readGeometry(const QByteArray& json,
                                                 const GeoJsonReadOptions& options = {}) const;
};

} // namespace format
} // namespace maplite
