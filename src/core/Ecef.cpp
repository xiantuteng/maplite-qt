#include "maplite/core/Ecef.h"
#include "maplite/core/Projection.h"

#include <QtMath>
#include <algorithm>

namespace maplite {
namespace proj {
namespace {

constexpr double kDeg2Rad = kPi / 180.0;
constexpr double kRad2Deg = 180.0 / kPi;

} // namespace

Vec3d ecefFromGeodetic(double lonDeg, double latDeg, double heightM)
{
    const double lon = lonDeg * kDeg2Rad;
    const double lat = latDeg * kDeg2Rad;
    const double sinLat = std::sin(lat);
    const double cosLat = std::cos(lat);
    const double n = kWgs84A / std::sqrt(1.0 - kWgs84E2 * sinLat * sinLat);
    const double r = (n + heightM) * cosLat;
    return {r * std::cos(lon), r * std::sin(lon),
            (n * (1.0 - kWgs84E2) + heightM) * sinLat};
}

void geodeticFromEcef(const Vec3d& ecef, double& lonDeg, double& latDeg, double& heightM)
{
    const double p = std::hypot(ecef.x, ecef.y);
    const double lon = std::atan2(ecef.y, ecef.x);
    if (p < 1e-9) {
        lonDeg = 0.0;
        latDeg = (ecef.z >= 0.0) ? 90.0 : -90.0;
        heightM = std::abs(ecef.z) - kWgs84A * (1.0 - kWgs84F);
        return;
    }

    double lat = std::atan2(ecef.z, p * (1.0 - kWgs84E2));
    double h = 0.0;
    for (int i = 0; i < 6; ++i) {
        const double sinLat = std::sin(lat);
        const double n = kWgs84A / std::sqrt(1.0 - kWgs84E2 * sinLat * sinLat);
        h = p / std::max(1e-12, std::cos(lat)) - n;
        const double next = std::atan2(ecef.z, p * (1.0 - kWgs84E2 * n / (n + h)));
        if (std::abs(next - lat) < 1e-13) {
            lat = next;
            break;
        }
        lat = next;
    }
    const double sinLat = std::sin(lat);
    const double n = kWgs84A / std::sqrt(1.0 - kWgs84E2 * sinLat * sinLat);
    // Use the more stable height formula near the poles.
    if (std::abs(std::cos(lat)) > 0.5) {
        h = p / std::cos(lat) - n;
    } else {
        h = ecef.z / std::max(1e-12, sinLat) - n * (1.0 - kWgs84E2);
    }
    lonDeg = lon * kRad2Deg;
    latDeg = lat * kRad2Deg;
    heightM = h;
}

void enuBasis(double lonDeg, double latDeg, Vec3d& east, Vec3d& north, Vec3d& up)
{
    const double lon = lonDeg * kDeg2Rad;
    const double lat = latDeg * kDeg2Rad;
    const double sl = std::sin(lat);
    const double cl = std::cos(lat);
    const double so = std::sin(lon);
    const double co = std::cos(lon);
    east = {-so, co, 0.0};
    north = {-sl * co, -sl * so, cl};
    up = {cl * co, cl * so, sl};
}

Vec3d ecefToEnu(const Vec3d& ecef, const Vec3d& anchorEcef,
                const Vec3d& east, const Vec3d& north, const Vec3d& up)
{
    const Vec3d d = ecef - anchorEcef;
    return {d.dot(east), d.dot(north), d.dot(up)};
}

Vec3d enuToEcef(const Vec3d& enu, const Vec3d& anchorEcef,
                const Vec3d& east, const Vec3d& north, const Vec3d& up)
{
    return anchorEcef + east * enu.x + north * enu.y + up * enu.z;
}

Vec3d ellipsoidPoint(double lonDeg, double latDeg, double heightM)
{
    return ecefFromGeodetic(lonDeg, latDeg, heightM);
}

Vec3d geodeticUp(double lonDeg, double latDeg)
{
    const double lon = lonDeg * kDeg2Rad;
    const double lat = latDeg * kDeg2Rad;
    return {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

Vec3d ecefToUnitSphere(const Vec3d& ecef, double radiusScale)
{
    double lon = 0.0, lat = 0.0, h = 0.0;
    geodeticFromEcef(ecef, lon, lat, h);
    const double lonRad = lon * kDeg2Rad;
    const double latRad = lat * kDeg2Rad;
    const double r = radiusScale + h / kWgs84A;
    const double cl = std::cos(latRad);
    return {r * cl * std::cos(lonRad), r * cl * std::sin(lonRad), r * std::sin(latRad)};
}

} // namespace proj
} // namespace maplite
