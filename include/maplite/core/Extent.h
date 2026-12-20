#pragma once

#include "maplite/core/Coordinate.h"

#include <QMetaType>
#include <algorithm>
#include <cmath>
#include <limits>

namespace maplite {

struct Extent {
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();

    constexpr Extent() noexcept = default;
    constexpr Extent(double minXVal, double minYVal, double maxXVal, double maxYVal) noexcept
        : minX(minXVal), minY(minYVal), maxX(maxXVal), maxY(maxYVal)
    {
    }

    static Extent empty() noexcept { return Extent{}; }

    static Extent world3857() noexcept
    {
        constexpr double half = 20037508.342789244;
        return Extent(-half, -half, half, half);
    }

    static Extent world4326() noexcept { return Extent(-180.0, -90.0, 180.0, 90.0); }

    bool isValid() const noexcept
    {
        return std::isfinite(minX) && std::isfinite(minY) && std::isfinite(maxX)
            && std::isfinite(maxY) && minX <= maxX && minY <= maxY;
    }

    bool isEmpty() const noexcept { return !isValid(); }

    bool isFinite() const noexcept { return isValid(); }

    double width() const noexcept { return isValid() ? (maxX - minX) : 0.0; }
    double height() const noexcept { return isValid() ? (maxY - minY) : 0.0; }

    Coordinate center() const noexcept
    {
        return Coordinate{(minX + maxX) * 0.5, (minY + maxY) * 0.5};
    }

    bool contains(double x, double y) const noexcept
    {
        return isValid() && x >= minX && x <= maxX && y >= minY && y <= maxY;
    }

    bool contains(const Coordinate& c) const noexcept { return contains(c.x, c.y); }

    bool contains(const Extent& o) const noexcept
    {
        return isValid() && o.isValid() && o.minX >= minX && o.maxX <= maxX
            && o.minY >= minY && o.maxY <= maxY;
    }

    bool intersects(const Extent& other) const noexcept
    {
        if (!isValid() || !other.isValid()) {
            return false;
        }
        return minX <= other.maxX && maxX >= other.minX && minY <= other.maxY
            && maxY >= other.minY;
    }

    Extent intersection(const Extent& other) const noexcept
    {
        if (!intersects(other)) {
            return empty();
        }
        return Extent{std::max(minX, other.minX), std::max(minY, other.minY),
                      std::min(maxX, other.maxX), std::min(maxY, other.maxY)};
    }

    void expand(double x, double y) noexcept { expandToInclude(x, y); }
    void expand(const Coordinate& c) noexcept { expandToInclude(c); }
    void expand(const Extent& other) noexcept { expandToInclude(other); }

    void expandToInclude(double x, double y) noexcept
    {
        if (!std::isfinite(x) || !std::isfinite(y)) {
            return;
        }
        minX = std::min(minX, x);
        minY = std::min(minY, y);
        maxX = std::max(maxX, x);
        maxY = std::max(maxY, y);
    }

    void expandToInclude(const Coordinate& c) noexcept { expandToInclude(c.x, c.y); }

    void expandToInclude(const Extent& other) noexcept
    {
        if (!other.isValid()) {
            return;
        }
        expandToInclude(other.minX, other.minY);
        expandToInclude(other.maxX, other.maxY);
    }

    Extent buffered(double distance) const noexcept { return padded(distance); }

    Extent padded(double margin) const noexcept
    {
        if (!isValid()) {
            return empty();
        }
        return Extent{minX - margin, minY - margin, maxX + margin, maxY + margin};
    }

    bool approximatelyEqual(const Extent& o, double eps = 1e-6) const noexcept
    {
        return std::abs(minX - o.minX) <= eps && std::abs(minY - o.minY) <= eps
            && std::abs(maxX - o.maxX) <= eps && std::abs(maxY - o.maxY) <= eps;
    }
};

} // namespace maplite

Q_DECLARE_METATYPE(maplite::Extent)
