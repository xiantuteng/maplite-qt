#include "maplite/geom/Geometry.h"
#include "maplite/core/Projection.h"

#include <algorithm>
#include <cmath>
#include <limits>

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

int openRingCount(const QVector<Coordinate>& ring)
{
    const int n = ring.size();
    if (n >= 2 && ring.first().approximatelyEqual(ring.last(), 1e-12)) {
        return n - 1;
    }
    return n;
}

bool segmentsIntersect(const Coordinate& a, const Coordinate& b,
                       const Coordinate& c, const Coordinate& d)
{
    const auto cross = [](const Coordinate& p, const Coordinate& q, const Coordinate& r) {
        return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x);
    };
    const double d1 = cross(a, b, c);
    const double d2 = cross(a, b, d);
    const double d3 = cross(c, d, a);
    const double d4 = cross(c, d, b);
    if (((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0))
        && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0))) {
        return true;
    }
    const auto onSeg = [](const Coordinate& p, const Coordinate& q, const Coordinate& r) {
        return std::min(p.x, r.x) - 1e-12 <= q.x && q.x <= std::max(p.x, r.x) + 1e-12
            && std::min(p.y, r.y) - 1e-12 <= q.y && q.y <= std::max(p.y, r.y) + 1e-12;
    };
    if (std::abs(d1) <= 1e-12 && onSeg(a, c, b)) {
        return true;
    }
    if (std::abs(d2) <= 1e-12 && onSeg(a, d, b)) {
        return true;
    }
    if (std::abs(d3) <= 1e-12 && onSeg(c, a, d)) {
        return true;
    }
    if (std::abs(d4) <= 1e-12 && onSeg(c, b, d)) {
        return true;
    }
    return false;
}

bool lineIntersectsExtent(const QVector<Coordinate>& coords, const Extent& ext)
{
    if (!ext.isValid() || coords.isEmpty()) {
        return false;
    }
    for (const Coordinate& c : coords) {
        if (ext.contains(c)) {
            return true;
        }
    }
    if (coords.size() < 2) {
        return false;
    }
    const Coordinate bl(ext.minX, ext.minY);
    const Coordinate br(ext.maxX, ext.minY);
    const Coordinate tr(ext.maxX, ext.maxY);
    const Coordinate tl(ext.minX, ext.maxY);
    for (int i = 1; i < coords.size(); ++i) {
        const Coordinate& a = coords[i - 1];
        const Coordinate& b = coords[i];
        if (segmentsIntersect(a, b, bl, br) || segmentsIntersect(a, b, br, tr)
            || segmentsIntersect(a, b, tr, tl) || segmentsIntersect(a, b, tl, bl)) {
            return true;
        }
    }
    return false;
}

Coordinate closestOnPolyline(const QVector<Coordinate>& coords, const Coordinate& c)
{
    if (coords.isEmpty()) {
        return Coordinate::invalid();
    }
    if (coords.size() == 1) {
        return coords.first();
    }
    Coordinate best = coords.first();
    double bestD = std::numeric_limits<double>::infinity();
    for (int i = 1; i < coords.size(); ++i) {
        const Coordinate p = closestPointOnSegment(c, coords[i - 1], coords[i]);
        const double d = c.distance2D(p);
        if (d < bestD) {
            bestD = d;
            best = p;
        }
    }
    return best;
}

void transformCoords(QVector<Coordinate>& coords, const QString& fromCode, const QString& toCode)
{
    for (Coordinate& c : coords) {
        c = proj::transform(c, fromCode, toCode);
    }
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

Coordinate closestPointOnSegment(const Coordinate& p, const Coordinate& a, const Coordinate& b)
{
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 1e-24) {
        return a;
    }
    double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
    t = std::clamp(t, 0.0, 1.0);
    Coordinate out(a.x + t * dx, a.y + t * dy);
    if (a.hasZ || b.hasZ) {
        out.z = a.z + t * (b.z - a.z);
        out.hasZ = true;
    }
    return out;
}

bool pointInRing(const Coordinate& p, const QVector<Coordinate>& ring)
{
    const int n = openRingCount(ring);
    if (n < 3) {
        return false;
    }
    bool inside = false;
    for (int i = 0, j = n - 1; i < n; j = i++) {
        const Coordinate& a = ring[i];
        const Coordinate& b = ring[j];
        const bool intersect = ((a.y > p.y) != (b.y > p.y))
            && (p.x < (b.x - a.x) * (p.y - a.y) / ((b.y - a.y) + 0.0) + a.x);
        if (intersect) {
            inside = !inside;
        }
    }
    return inside;
}

bool Geometry::intersectsExtent(const Extent& ext) const
{
    return ext.isValid() && extent().intersects(ext);
}

Coordinate Geometry::closestPoint(const Coordinate& c) const
{
    const Extent e = extent();
    if (!e.isValid()) {
        return Coordinate::invalid();
    }
    return Coordinate(std::clamp(c.x, e.minX, e.maxX), std::clamp(c.y, e.minY, e.maxY));
}

bool Geometry::isEmpty() const
{
    return !extent().isValid();
}

Extent Point::extent() const
{
    if (empty_) {
        return Extent::empty();
    }
    return Extent(coordinate_.x, coordinate_.y, coordinate_.x, coordinate_.y);
}

std::unique_ptr<Geometry> Point::clone() const
{
    if (empty_) {
        return std::make_unique<Point>(Point::empty());
    }
    return std::make_unique<Point>(coordinate_);
}

void Point::transform(const QString& fromCode, const QString& toCode)
{
    if (empty_) {
        return;
    }
    coordinate_ = proj::transform(coordinate_, fromCode, toCode);
}

bool Point::intersectsExtent(const Extent& ext) const
{
    return !empty_ && ext.contains(coordinate_);
}

Coordinate Point::closestPoint(const Coordinate&) const
{
    if (empty_) {
        return Coordinate::invalid();
    }
    return coordinate_;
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
    transformCoords(coordinates_, fromCode, toCode);
}

bool LineString::intersectsExtent(const Extent& ext) const
{
    return lineIntersectsExtent(coordinates_, ext);
}

Coordinate LineString::closestPoint(const Coordinate& c) const
{
    return closestOnPolyline(coordinates_, c);
}

Extent Polygon::extent() const
{
    if (rings_.isEmpty()) {
        return Extent::empty();
    }
    Extent e = extentOfCoords(rings_.first());
    for (int i = 1; i < rings_.size(); ++i) {
        e.expand(extentOfCoords(rings_.at(i)));
    }
    return e;
}

std::unique_ptr<Geometry> Polygon::clone() const
{
    return std::make_unique<Polygon>(rings_);
}

void Polygon::transform(const QString& fromCode, const QString& toCode)
{
    for (QVector<Coordinate>& ring : rings_) {
        transformCoords(ring, fromCode, toCode);
    }
}

bool Polygon::contains(const Coordinate& c) const
{
    if (rings_.isEmpty() || !pointInRing(c, rings_.first())) {
        return false;
    }
    for (int i = 1; i < rings_.size(); ++i) {
        if (pointInRing(c, rings_.at(i))) {
            return false;
        }
    }
    return true;
}

bool Polygon::intersectsExtent(const Extent& ext) const
{
    if (!ext.isValid() || rings_.isEmpty()) {
        return false;
    }
    if (!extent().intersects(ext)) {
        return false;
    }
    if (contains(ext.center()) || contains(Coordinate(ext.minX, ext.minY))
        || contains(Coordinate(ext.maxX, ext.minY)) || contains(Coordinate(ext.maxX, ext.maxY))
        || contains(Coordinate(ext.minX, ext.maxY))) {
        return true;
    }
    for (const QVector<Coordinate>& ring : rings_) {
        if (lineIntersectsExtent(ring, ext)) {
            return true;
        }
    }
    return false;
}

Coordinate Polygon::closestPoint(const Coordinate& c) const
{
    if (isEmpty()) {
        return Coordinate::invalid();
    }
    if (contains(c)) {
        return c;
    }
    Coordinate best = closestOnPolyline(rings_.first(), c);
    double bestD = c.distance2D(best);
    for (int i = 1; i < rings_.size(); ++i) {
        const Coordinate p = closestOnPolyline(rings_.at(i), c);
        const double d = c.distance2D(p);
        if (d < bestD) {
            bestD = d;
            best = p;
        }
    }
    return best;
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

Extent MultiPoint::extent() const
{
    return extentOfCoords(coordinates_);
}

std::unique_ptr<Geometry> MultiPoint::clone() const
{
    return std::make_unique<MultiPoint>(coordinates_);
}

void MultiPoint::transform(const QString& fromCode, const QString& toCode)
{
    transformCoords(coordinates_, fromCode, toCode);
}

bool MultiPoint::intersectsExtent(const Extent& ext) const
{
    for (const Coordinate& c : coordinates_) {
        if (ext.contains(c)) {
            return true;
        }
    }
    return false;
}

Coordinate MultiPoint::closestPoint(const Coordinate& c) const
{
    if (coordinates_.isEmpty()) {
        return Coordinate::invalid();
    }
    Coordinate best = coordinates_.first();
    double bestD = c.distance2D(best);
    for (int i = 1; i < coordinates_.size(); ++i) {
        const double d = c.distance2D(coordinates_.at(i));
        if (d < bestD) {
            bestD = d;
            best = coordinates_.at(i);
        }
    }
    return best;
}

Extent MultiLineString::extent() const
{
    Extent e = Extent::empty();
    for (const QVector<Coordinate>& line : lines_) {
        e.expand(extentOfCoords(line));
    }
    return e;
}

std::unique_ptr<Geometry> MultiLineString::clone() const
{
    return std::make_unique<MultiLineString>(lines_);
}

void MultiLineString::transform(const QString& fromCode, const QString& toCode)
{
    for (QVector<Coordinate>& line : lines_) {
        transformCoords(line, fromCode, toCode);
    }
}

bool MultiLineString::intersectsExtent(const Extent& ext) const
{
    for (const QVector<Coordinate>& line : lines_) {
        if (lineIntersectsExtent(line, ext)) {
            return true;
        }
    }
    return false;
}

Coordinate MultiLineString::closestPoint(const Coordinate& c) const
{
    Coordinate best = Coordinate::invalid();
    double bestD = std::numeric_limits<double>::infinity();
    bool any = false;
    for (const QVector<Coordinate>& line : lines_) {
        const Coordinate p = closestOnPolyline(line, c);
        if (!p.isValid()) {
            continue;
        }
        const double d = c.distance2D(p);
        if (!any || d < bestD) {
            bestD = d;
            best = p;
            any = true;
        }
    }
    return any ? best : Coordinate::invalid();
}

Extent MultiPolygon::extent() const
{
    Extent e = Extent::empty();
    for (const auto& poly : polygons_) {
        if (!poly.isEmpty()) {
            e.expand(extentOfCoords(poly.first()));
        }
    }
    return e;
}

std::unique_ptr<Geometry> MultiPolygon::clone() const
{
    return std::make_unique<MultiPolygon>(polygons_);
}

void MultiPolygon::transform(const QString& fromCode, const QString& toCode)
{
    for (auto& poly : polygons_) {
        for (QVector<Coordinate>& ring : poly) {
            transformCoords(ring, fromCode, toCode);
        }
    }
}

bool MultiPolygon::intersectsExtent(const Extent& ext) const
{
    for (const auto& rings : polygons_) {
        Polygon p(rings);
        if (p.intersectsExtent(ext)) {
            return true;
        }
    }
    return false;
}

Coordinate MultiPolygon::closestPoint(const Coordinate& c) const
{
    Coordinate best = Coordinate::invalid();
    double bestD = std::numeric_limits<double>::infinity();
    bool any = false;
    for (const auto& rings : polygons_) {
        Polygon p(rings);
        const Coordinate pt = p.closestPoint(c);
        if (!pt.isValid()) {
            continue;
        }
        const double d = c.distance2D(pt);
        if (!any || d < bestD) {
            bestD = d;
            best = pt;
            any = true;
        }
    }
    return any ? best : Coordinate::invalid();
}

Extent Circle::extent() const
{
    const double r = std::abs(radius_);
    return Extent(center_.x - r, center_.y - r, center_.x + r, center_.y + r);
}

std::unique_ptr<Geometry> Circle::clone() const
{
    return std::make_unique<Circle>(center_, radius_);
}

void Circle::transform(const QString& fromCode, const QString& toCode)
{
    const Coordinate edge(center_.x + radius_, center_.y);
    center_ = proj::transform(center_, fromCode, toCode);
    const Coordinate edgeT = proj::transform(edge, fromCode, toCode);
    radius_ = center_.distance2D(edgeT);
}

bool Circle::intersectsExtent(const Extent& ext) const
{
    if (!ext.isValid()) {
        return false;
    }
    const Coordinate closest(std::clamp(center_.x, ext.minX, ext.maxX),
                             std::clamp(center_.y, ext.minY, ext.maxY));
    return center_.distance2D(closest) <= std::abs(radius_) + 1e-12;
}

bool Circle::isEmpty() const
{
    return false;
}

Coordinate Circle::closestPoint(const Coordinate& c) const
{
    const double r = std::abs(radius_);
    const double d = center_.distance2D(c);
    if (d <= r || d < 1e-18) {
        return (d <= r) ? c : center_;
    }
    const double s = r / d;
    Coordinate out(center_.x + (c.x - center_.x) * s, center_.y + (c.y - center_.y) * s);
    if (center_.hasZ) {
        out.z = center_.z;
        out.hasZ = true;
    }
    return out;
}

Extent GeometryCollection::extent() const
{
    Extent e = Extent::empty();
    for (const auto& g : geometries_) {
        if (g) {
            e.expand(g->extent());
        }
    }
    return e;
}

std::unique_ptr<Geometry> GeometryCollection::clone() const
{
    QVector<std::shared_ptr<Geometry>> cloned;
    cloned.reserve(geometries_.size());
    for (const auto& g : geometries_) {
        if (g) {
            cloned.push_back(std::shared_ptr<Geometry>(g->clone()));
        }
    }
    return std::make_unique<GeometryCollection>(cloned);
}

void GeometryCollection::transform(const QString& fromCode, const QString& toCode)
{
    for (auto& g : geometries_) {
        if (g) {
            g->transform(fromCode, toCode);
        }
    }
}

bool GeometryCollection::intersectsExtent(const Extent& ext) const
{
    for (const auto& g : geometries_) {
        if (g && g->intersectsExtent(ext)) {
            return true;
        }
    }
    return false;
}

Coordinate GeometryCollection::closestPoint(const Coordinate& c) const
{
    Coordinate best = Coordinate::invalid();
    double bestD = std::numeric_limits<double>::infinity();
    bool any = false;
    for (const auto& g : geometries_) {
        if (!g) {
            continue;
        }
        const Coordinate p = g->closestPoint(c);
        if (!p.isValid()) {
            continue;
        }
        const double d = c.distance2D(p);
        if (!any || d < bestD) {
            bestD = d;
            best = p;
            any = true;
        }
    }
    return any ? best : Coordinate::invalid();
}

} // namespace geom
} // namespace maplite
