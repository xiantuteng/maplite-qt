#pragma once

#include "maplite/feature/Feature.h"

#include <QByteArray>
#include <QString>
#include <QVector>
#include <memory>

namespace maplite {
namespace format {

/** 统一矢量格式读取选项（对标 OpenLayers featureProjection/dataProjection）。 */
struct VectorReadOptions {
    QString dataProjection = QStringLiteral("EPSG:4326");
    /** 目标地图投影；为空时保留数据原投影坐标。 */
    QString featureProjection = QStringLiteral("EPSG:3857");
};

/** KML 读取（Placemark 点/线/面/多几何，name/description 属性）。 */
class KmlFormat {
public:
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& xml,
                                                   const VectorReadOptions& options = {}) const;
};

/** GPX 读取（wpt/trk/rte，含时间/高程）。 */
class GpxFormat {
public:
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& xml,
                                                   const VectorReadOptions& options = {}) const;
};

/** IGC 滑翔轨迹读取（B 记录轨迹点、H 头信息）。 */
class IgcFormat {
public:
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& igc,
                                                   const VectorReadOptions& options = {}) const;
};

/** OSM XML 读取（node/way 与 tags，闭合 way 作为面）。 */
class OsmXmlFormat {
public:
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& xml,
                                                   const VectorReadOptions& options = {}) const;
};

/** TopoJSON 读取（arcs/transform/objects 各几何类型）。 */
class TopoJsonFormat {
public:
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& json,
                                                   const VectorReadOptions& options = {}) const;
};

/** WKB 几何读写（Point/LineString/Polygon/MultiPoint/MultiLineString/MultiPolygon/GeometryCollection，支持 Z/M 读取）。 */
class WkbFormat {
public:
    QVector<std::shared_ptr<Feature>> readFeatures(const QByteArray& wkb,
                                                   const VectorReadOptions& options = {}) const;
    /** 将几何写入 WKB（2D，小端）；不支持 Circle 时返回空。 */
    QByteArray writeGeometry(const geom::Geometry& geometry) const;
};

} // namespace format
} // namespace maplite
