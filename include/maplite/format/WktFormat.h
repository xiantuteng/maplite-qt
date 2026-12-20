#pragma once

#include "maplite/geom/Geometry.h"

#include <QString>
#include <memory>

namespace maplite {
namespace format {

struct WktReadOptions {
    /** Source CRS of WKT coordinates (default EPSG:4326). */
    QString dataProjection = QStringLiteral("EPSG:4326");
    /** Target map projection. Empty = keep data projection. */
    QString featureProjection;
};

struct WktWriteOptions {
    QString dataProjection = QStringLiteral("EPSG:4326");
    QString featureProjection;
    bool includeZ = true;
};

/**
 * 递归下降 WKT 读写器，支持 Point / LineString / Polygon（含洞）、
 * Multi*、GeometryCollection 以及 Z / ZM。非法输入或过深嵌套返回 nullptr。
 * 空几何按 EMPTY 往返，坐标之间必须有空白，维度声明与坐标个数严格一致。
 */
class WktFormat {
public:
    std::shared_ptr<geom::Geometry> readGeometry(const QString& wkt,
                                                 const WktReadOptions& options = {}) const;
    QString writeGeometry(const geom::Geometry& geometry,
                          const WktWriteOptions& options = {}) const;
};

} // namespace format
} // namespace maplite
