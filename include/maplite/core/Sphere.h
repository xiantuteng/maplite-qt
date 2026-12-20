#pragma once

#include "maplite/core/Coordinate.h"

#include <QString>
#include <QVector>

namespace maplite {
namespace sphere {

/** Mean Earth radius used by OpenLayers ol/sphere (meters). */
constexpr double kEarthRadiusMeters = 6371008.8;

/**
 * Haversine great-circle distance between two WGS84 lon/lat points (degrees).
 * Default radius matches OpenLayers DEFAULT_RADIUS (6371008.8 m).
 */
double getDistance(double lon1, double lat1, double lon2, double lat2,
                   double radius = kEarthRadiusMeters);

/**
 * Geodesic length of a polyline. Coordinates are transformed from
 * `projectionCode` to EPSG:4326 before summing Haversine segments.
 */
double getLength(const QVector<Coordinate>& coords,
                 const QString& projectionCode = QStringLiteral("EPSG:4326"),
                 double radius = kEarthRadiusMeters);

/**
 * 球面多边形面积（外环减洞）。坐标会从 projectionCode 变换到 EPSG:4326。
 * 经度差归一化到 [-π, π]，以正确处理跨越日界线的边。返回平方米。
 */
double getArea(const QVector<QVector<Coordinate>>& rings,
               const QString& projectionCode = QStringLiteral("EPSG:4326"),
               double radius = kEarthRadiusMeters);

} // namespace sphere
} // namespace maplite
