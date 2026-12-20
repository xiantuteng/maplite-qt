#include "maplite/core/Sphere.h"
#include "maplite/core/Projection.h"

#include <cmath>

namespace maplite {
namespace sphere {
namespace {

constexpr double kDeg2Rad = proj::kPi / 180.0;

double haversine(double lon1, double lat1, double lon2, double lat2, double radius)
{
    const double phi1 = lat1 * kDeg2Rad;
    const double phi2 = lat2 * kDeg2Rad;
    const double dPhi = (lat2 - lat1) * kDeg2Rad;
    const double dLambda = (lon2 - lon1) * kDeg2Rad;
    const double sinDPhi = std::sin(dPhi * 0.5);
    const double sinDLambda = std::sin(dLambda * 0.5);
    const double a = sinDPhi * sinDPhi
        + std::cos(phi1) * std::cos(phi2) * sinDLambda * sinDLambda;
    const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1.0 - a)));
    return radius * c;
}

Coordinate toLonLatCoord(const Coordinate& c, const QString& projectionCode)
{
    const QString code = projectionCode.trimmed().isEmpty()
        ? QStringLiteral("EPSG:4326")
        : projectionCode;
    if (code.compare(QStringLiteral("EPSG:4326"), Qt::CaseInsensitive) == 0) {
        return c;
    }
    return proj::transform(c, code, QStringLiteral("EPSG:4326"));
}

int ringVertexCount(const QVector<Coordinate>& ring)
{
    const int n = ring.size();
    if (n >= 2 && ring.first().approximatelyEqual(ring.last(), 1e-12)) {
        return n - 1;
    }
    return n;
}

/**
 * Spherical polygon area (Chamberlain & Duquette / OpenLayers ringArea).
 * Input coordinates are WGS84 degrees.
 */
double ringAreaLonLat(const QVector<Coordinate>& ring, double radius)
{
    const int n = ringVertexCount(ring);
    if (n < 3) {
        return 0.0;
    }
    double area = 0.0;
    double lonPrev = ring[n - 1].x * kDeg2Rad;
    double latPrev = ring[n - 1].y * kDeg2Rad;
    for (int i = 0; i < n; ++i) {
        const double lon = ring[i].x * kDeg2Rad;
        const double lat = ring[i].y * kDeg2Rad;
        // 将经度差归一化到 [-π, π]，使跨越 ±180° 的边走短弧。
        double dlon = lon - lonPrev;
        if (dlon > proj::kPi) {
            dlon -= 2.0 * proj::kPi;
        } else if (dlon < -proj::kPi) {
            dlon += 2.0 * proj::kPi;
        }
        area += dlon * (2.0 + std::sin(latPrev) + std::sin(lat));
        lonPrev = lon;
        latPrev = lat;
    }
    return std::abs(area * radius * radius / 2.0);
}

} // namespace

double getDistance(double lon1, double lat1, double lon2, double lat2, double radius)
{
    if (!(radius > 0.0)) {
        radius = kEarthRadiusMeters;
    }
    return haversine(lon1, lat1, lon2, lat2, radius);
}

double getLength(const QVector<Coordinate>& coords, const QString& projectionCode, double radius)
{
    if (coords.size() < 2) {
        return 0.0;
    }
    double length = 0.0;
    Coordinate prev = toLonLatCoord(coords.first(), projectionCode);
    for (int i = 1; i < coords.size(); ++i) {
        const Coordinate cur = toLonLatCoord(coords.at(i), projectionCode);
        length += getDistance(prev.x, prev.y, cur.x, cur.y, radius);
        prev = cur;
    }
    return length;
}

double getArea(const QVector<QVector<Coordinate>>& rings, const QString& projectionCode, double radius)
{
    if (rings.isEmpty()) {
        return 0.0;
    }
    auto toLonLatRing = [&](const QVector<Coordinate>& ring) {
        QVector<Coordinate> out;
        out.reserve(ring.size());
        for (const Coordinate& c : ring) {
            out.push_back(toLonLatCoord(c, projectionCode));
        }
        return out;
    };

    double area = ringAreaLonLat(toLonLatRing(rings.first()), radius);
    for (int i = 1; i < rings.size(); ++i) {
        area -= ringAreaLonLat(toLonLatRing(rings.at(i)), radius);
    }
    return std::max(0.0, area);
}

} // namespace sphere
} // namespace maplite
