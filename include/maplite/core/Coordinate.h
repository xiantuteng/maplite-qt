#pragma once

#include <QMetaType>
#include <cmath>
#include <limits>

namespace maplite {

struct Coordinate {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    bool hasZ = false;

    constexpr Coordinate() noexcept = default;
    constexpr Coordinate(double xVal, double yVal) noexcept
        : x(xVal), y(yVal), z(0.0), hasZ(false)
    {
    }
    constexpr Coordinate(double xVal, double yVal, double zVal) noexcept
        : x(xVal), y(yVal), z(zVal), hasZ(true)
    {
    }

    /** 无效坐标（NaN），用于空几何的 closestPoint 等场景。 */
    static Coordinate invalid() noexcept
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        return Coordinate(nan, nan);
    }

    bool isFinite() const noexcept
    {
        return std::isfinite(x) && std::isfinite(y) && (!hasZ || std::isfinite(z));
    }

    /** 坐标是否可用于距离/命中计算。 */
    bool isValid() const noexcept { return isFinite(); }

    double distance2D(const Coordinate& other) const noexcept
    {
        return std::hypot(x - other.x, y - other.y);
    }

    bool approximatelyEqual(const Coordinate& o, double eps = 1e-6) const noexcept
    {
        if (std::abs(x - o.x) > eps || std::abs(y - o.y) > eps) {
            return false;
        }
        if (hasZ || o.hasZ) {
            return std::abs(z - o.z) <= eps;
        }
        return true;
    }

    bool operator==(const Coordinate& other) const noexcept
    {
        return x == other.x && y == other.y && z == other.z && hasZ == other.hasZ;
    }

    bool operator!=(const Coordinate& other) const noexcept { return !(*this == other); }
};

} // namespace maplite

Q_DECLARE_METATYPE(maplite::Coordinate)
