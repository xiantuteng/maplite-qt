#pragma once

#include "maplite/core/Mat4d.h"

#include <cmath>

namespace maplite {
namespace proj {

using maplite::Vec3d;

constexpr double kWgs84A = 6378137.0;
constexpr double kWgs84F = 1.0 / 298.257223563;
constexpr double kWgs84E2 = kWgs84F * (2.0 - kWgs84F);

Vec3d ecefFromGeodetic(double lonDeg, double latDeg, double heightM = 0.0);
void geodeticFromEcef(const Vec3d& ecef, double& lonDeg, double& latDeg, double& heightM);
void enuBasis(double lonDeg, double latDeg, Vec3d& east, Vec3d& north, Vec3d& up);
Vec3d ecefToEnu(const Vec3d& ecef, const Vec3d& anchorEcef,
                const Vec3d& east, const Vec3d& north, const Vec3d& up);
Vec3d enuToEcef(const Vec3d& enu, const Vec3d& anchorEcef,
                const Vec3d& east, const Vec3d& north, const Vec3d& up);
/** WGS84 ellipsoid surface point in ECEF meters. */
Vec3d ellipsoidPoint(double lonDeg, double latDeg, double heightM = 0.0);
/** Geodetic normal (up) in ECEF. */
Vec3d geodeticUp(double lonDeg, double latDeg);
/** Convert ECEF meters to a unit-sphere position using geodetic lon/lat and height/a. */
Vec3d ecefToUnitSphere(const Vec3d& ecef, double radiusScale = 1.0);

} // namespace proj
} // namespace maplite
