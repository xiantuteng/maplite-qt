#include "maplite/geom/Geometry.h"
#include "maplite/core/Projection.h"

#include <algorithm>
#include <cmath>

namespace maplite {
namespace geom {
namespace {

Extent extentOfCoords(const QVector<Coordinate>& coords)
{
    Extent e = Extent::empty();
    for (const Coordinate& c : coords) {
        e.expand(c);
    }
    return e;
}

bool pointInTriangle(const Coordinate& p,
                     const Coordinate& a,
                     const Coordinate& b,
                     const Coordinate& c)
{
    const double area = signedArea({a, b, c, a});
    if (std::abs(area) < 1e-18) {
        return false;
    }
    const double s1 = signedArea({p, a, b, p});
    const double s2 = signedArea({p, b, c, p});
    const double s3 = signedArea({p, c, a, p});
    const bool hasNeg = (s1 < 0) || (s2 < 0) || (s3 < 0);
    const bool hasPos = (s1 > 0) || (s2 > 0) || (s3 > 0);
    return !(hasNeg && hasPos);
}

bool isEar(const QVector<Coordinate>& ring, int prev, int curr, int next,
           const QVector<int>& reflex)
{
    const Coordinate& a = ring[prev];
    const Coordinate& b = ring[curr];
    const Coordinate& c = ring[next];
    // Ear tip must be convex (positive area for CCW).
    if (signedArea({a, b, c, a}) <= 0.0) {
        return false;
    }
    for (int idx : reflex) {
        if (idx == prev || idx == curr || idx == next) {
            continue;
        }
        if (pointInTriangle(ring[idx], a, b, c)) {
            return false;
        }
    }
    return true;
}

} // namespace

double signedArea(const QVector<Coordinate>& ring)
{
    if (ring.size() < 3) {
        return 0.0;
    }
    double area = 0.0;
    const int n = ring.size();
    // Prefer excluding duplicate closing vertex.
    const int count = (n >= 2 && ring.first().approximatelyEqual(ring.last(), 1e-12)) ? n - 1 : n;
    for (int i = 0; i < count; ++i) {
        const Coordinate& a = ring[i];
        const Coordinate& b = ring[(i + 1) % count];
        area += a.x * b.y - b.x * a.y;
    }
    return 0.5 * area;
}

Extent Point::extent() const
{
    return Extent(coordinate_.x, coordinate_.y, coordinate_.x, coordinate_.y);
}

std::unique_ptr<Geometry> Point::clone() const
{
    return std::make_unique<Point>(coordinate_);
}

void Point::transform(const QString& fromCode, const QString& toCode)
{
    coordinate_ = proj::transform(coordinate_, fromCode, toCode);
}

Extent LineString::extent() const
{
    return extentOfCoords(coordinates_);
}

std::unique_ptr<Geometry> LineString::clone() const
{
    return std::make_unique<LineString>(coordinates_);
}

void LineString::transform(const QString& fromCode, const QString& toCode)
{
    for (Coordinate& c : coordinates_) {
        c = proj::transform(c, fromCode, toCode);
    }
}

Extent Polygon::extent() const
{
    if (rings_.isEmpty()) {
        return Extent::empty();
    }
    return extentOfCoords(rings_.first());
}

std::unique_ptr<Geometry> Polygon::clone() const
{
    return std::make_unique<Polygon>(rings_);
}

void Polygon::transform(const QString& fromCode, const QString& toCode)
{
    for (QVector<Coordinate>& ring : rings_) {
        for (Coordinate& c : ring) {
            c = proj::transform(c, fromCode, toCode);
        }
    }
}

void Polygon::closeRings()
{
    for (QVector<Coordinate>& ring : rings_) {
        if (ring.size() >= 3 && !ring.first().approximatelyEqual(ring.last(), 1e-12)) {
            ring.push_back(ring.first());
        }
    }
}

QVector<int> Polygon::triangulate() const
{
    QVector<int> indices;
    if (rings_.isEmpty() || rings_.first().size() < 3) {
        return indices;
    }

    QVector<Coordinate> ring = rings_.first();
    if (ring.size() >= 2 && ring.first().approximatelyEqual(ring.last(), 1e-12)) {
        ring.removeLast();
    }
    if (ring.size() < 3) {
        return indices;
    }

    // Ensure CCW orientation for ear clipping.
    if (signedArea(ring) < 0.0) {
        std::reverse(ring.begin(), ring.end());
    }

    QVector<int> verts;
    verts.reserve(ring.size());
    for (int i = 0; i < ring.size(); ++i) {
        verts.push_back(i);
    }

    // Map from working ring indices back to original vertex indices after possible reverse.
    // After reverse, positions still correspond to ring[] which we may have reversed in place.
    // For simplicity, triangulate on current ring and return indices into this ring copy;
    // callers that need original order should use this triangulation with the same ring.
    // We store indices into the (possibly reversed) open ring.
    int guard = 0;
    const int maxGuard = ring.size() * ring.size();
    while (verts.size() > 3 && guard++ < maxGuard) {
        QVector<int> reflex;
        const int n = verts.size();
        for (int i = 0; i < n; ++i) {
            const int prev = verts[(i + n - 1) % n];
            const int curr = verts[i];
            const int next = verts[(i + 1) % n];
            if (signedArea({ring[prev], ring[curr], ring[next], ring[prev]}) <= 0.0) {
                reflex.push_back(curr);
            }
        }

        bool clipped = false;
        for (int i = 0; i < n; ++i) {
            const int prev = verts[(i + n - 1) % n];
            const int curr = verts[i];
            const int next = verts[(i + 1) % n];
            if (isEar(ring, prev, curr, next, reflex)) {
                indices.push_back(prev);
                indices.push_back(curr);
                indices.push_back(next);
                verts.removeAt(i);
                clipped = true;
                break;
            }
        }
        if (!clipped) {
            break; // degenerate / self-intersecting
        }
    }

    if (verts.size() == 3) {
        indices.push_back(verts[0]);
        indices.push_back(verts[1]);
        indices.push_back(verts[2]);
    }
    return indices;
}

} // namespace geom
} // namespace maplite
