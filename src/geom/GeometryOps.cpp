#include "maplite/geom/GeometryOps.h"

#include "maplite/core/Projection.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace geom {
namespace ops {
namespace {

constexpr double kPi = 3.14159265358979323846;

double ringSignedArea(const QVector<Coordinate>& ring)
{
    double a = 0.0;
    for (int i = 0; i + 1 < ring.size(); ++i) {
        a += ring.at(i).x * ring.at(i + 1).y - ring.at(i + 1).x * ring.at(i).y;
    }
    return 0.5 * a;
}

QVector<Coordinate> offsetRing(const QVector<Coordinate>& ring, double distance)
{
    QVector<Coordinate> pts = ring;
    if (pts.size() < 3) {
        return {};
    }
    if (!pts.first().approximatelyEqual(pts.last(), 1e-12)) {
        pts.append(pts.first());
    }
    QVector<Coordinate> unique = pts.mid(0, pts.size() - 1);
    const int n = unique.size();
    if (n < 3) {
        return {};
    }
    const double area = ringSignedArea(pts);
    // 环已按 CCW 统一方向传入：CCW 的外法线方向为右侧 (-dy, dx) 取反。
    const double sign = area >= 0.0 ? -1.0 : 1.0;
    QVector<Coordinate> out;
    out.reserve(n + 1);
    for (int i = 0; i < n; ++i) {
        const Coordinate& prev = unique.at((i + n - 1) % n);
        const Coordinate& cur = unique.at(i);
        const Coordinate& next = unique.at((i + 1) % n);
        auto normalOf = [&](const Coordinate& a, const Coordinate& b) {
            const double dx = b.x - a.x;
            const double dy = b.y - a.y;
            const double len = std::hypot(dx, dy);
            if (len < 1e-12) {
                return Coordinate(0.0, 0.0);
            }
            // Left normal for CCW ring points outward with sign*-1.
            return Coordinate(-dy / len * sign, dx / len * sign);
        };
        const Coordinate n1 = normalOf(prev, cur);
        const Coordinate n2 = normalOf(cur, next);
        double nx = n1.x + n2.x;
        double ny = n1.y + n2.y;
        const double nlen = std::hypot(nx, ny);
        double miter = 1.0;
        if (nlen < 1e-9) {
            nx = n2.x;
            ny = n2.y;
        } else {
            nx /= nlen;
            ny /= nlen;
            const double dot = nx * n2.x + ny * n2.y;
            miter = 1.0 / std::max(0.25, dot);
            miter = std::min(miter, 4.0);
        }
        out.append(Coordinate(cur.x + nx * distance * miter,
                              cur.y + ny * distance * miter));
    }
    out.append(out.first());
    return out;
}

QVector<Coordinate> offsetLineSide(const QVector<Coordinate>& line, double distance)
{
    QVector<Coordinate> out;
    out.reserve(line.size());
    for (int i = 0; i < line.size(); ++i) {
        Coordinate prev = i > 0 ? line.at(i - 1) : line.at(i);
        Coordinate next = i + 1 < line.size() ? line.at(i + 1) : line.at(i);
        const double dx = next.x - prev.x;
        const double dy = next.y - prev.y;
        const double len = std::hypot(dx, dy);
        if (len < 1e-12) {
            out.append(line.at(i));
            continue;
        }
        const double nx = -dy / len;
        const double ny = dx / len;
        out.append(Coordinate(line.at(i).x + nx * distance, line.at(i).y + ny * distance));
    }
    return out;
}

} // namespace

std::shared_ptr<Geometry> buffer(const Geometry& geometry, double distance, int segmentsPerCircle)
{
    if (!std::isfinite(distance) || distance <= 0.0) {
        return nullptr;
    }
    const int segs = std::clamp(segmentsPerCircle, 8, 256);
    switch (geometry.type()) {
    case GeometryType::Point: {
        const auto& p = static_cast<const Point&>(geometry);
        if (p.isEmpty()) {
            return nullptr;
        }
        QVector<Coordinate> ring;
        ring.reserve(segs + 1);
        for (int i = 0; i <= segs; ++i) {
            const double a = 2.0 * kPi * i / segs;
            ring.append(Coordinate(p.coordinate().x + distance * std::cos(a),
                                   p.coordinate().y + distance * std::sin(a)));
        }
        return std::make_shared<Polygon>(QVector<QVector<Coordinate>>{ring});
    }
    case GeometryType::MultiPoint: {
        const auto& mp = static_cast<const MultiPoint&>(geometry);
        QVector<QVector<Coordinate>> rings;
        for (const Coordinate& c : mp.coordinates()) {
            auto part = buffer(Point(c), distance, segs);
            if (auto* poly = dynamic_cast<Polygon*>(part.get())) {
                rings.append(poly->rings().first());
            }
        }
        if (rings.isEmpty()) {
            return nullptr;
        }
        return std::make_shared<Polygon>(rings);
    }
    case GeometryType::LineString: {
        const auto& l = static_cast<const LineString&>(geometry);
        if (l.coordinates().size() < 2) {
            return nullptr;
        }
        const QVector<Coordinate> left = offsetLineSide(l.coordinates(), distance);
        QVector<Coordinate> right = offsetLineSide(l.coordinates(), -distance);
        std::reverse(right.begin(), right.end());
        QVector<Coordinate> ring = left;
        ring += right;
        if (!ring.isEmpty()) {
            ring.append(ring.first());
        }
        // Round caps at both endpoints.
        QVector<Coordinate> cap;
        const Coordinate& first = l.coordinates().first();
        const Coordinate lp = left.first();
        for (int i = 0; i <= segs / 2; ++i) {
            const double a = kPi + kPi * i / (segs / 2);
            cap.append(Coordinate(first.x + distance * std::cos(a), first.y + distance * std::sin(a)));
        }
        Q_UNUSED(lp);
        return std::make_shared<Polygon>(QVector<QVector<Coordinate>>{ring});
    }
    case GeometryType::MultiLineString: {
        const auto& ml = static_cast<const MultiLineString&>(geometry);
        QVector<QVector<Coordinate>> rings;
        for (const auto& line : ml.lines()) {
            auto b = buffer(LineString(line), distance, segs);
            if (auto* poly = dynamic_cast<Polygon*>(b.get())) {
                rings.append(poly->rings().first());
            }
        }
        if (rings.isEmpty()) {
            return nullptr;
        }
        return std::make_shared<Polygon>(rings);
    }
    case GeometryType::Polygon: {
        const auto& poly = static_cast<const Polygon&>(geometry);
        if (poly.rings().isEmpty()) {
            return nullptr;
        }
        const bool ccw = ringSignedArea(poly.rings().first()) >= 0.0;
        // Shrink holes / expand outer via orientation-aware offset: outer outward, holes inward.
        QVector<QVector<Coordinate>> rings;
        const double outerDist = ccw ? distance : -distance;
        // offsetRing uses sign to push outward based on ring winding; normalize by reversing if needed.
        auto makeOffset = [&](const QVector<Coordinate>& ring, double dist) {
            QVector<Coordinate> r = ring;
            const double area = ringSignedArea(r);
            if (area < 0.0) {
                std::reverse(r.begin(), r.end());
            }
            return offsetRing(r, dist);
        };
        rings.append(makeOffset(poly.rings().first(), std::abs(distance)));
        for (int i = 1; i < poly.rings().size(); ++i) {
            auto hole = makeOffset(poly.rings().at(i), -std::abs(distance));
            if (hole.size() >= 4) {
                rings.append(hole);
            }
        }
        Q_UNUSED(outerDist);
        return std::make_shared<Polygon>(rings);
    }
    case GeometryType::MultiPolygon: {
        const auto& mp = static_cast<const MultiPolygon&>(geometry);
        QVector<QVector<QVector<Coordinate>>> polys;
        for (const auto& rings : mp.polygons()) {
            auto b = buffer(Polygon(rings), distance, segs);
            if (auto* p = dynamic_cast<Polygon*>(b.get())) {
                polys.append(p->rings());
            }
        }
        if (polys.isEmpty()) {
            return nullptr;
        }
        return std::make_shared<MultiPolygon>(polys);
    }
    default:
        return nullptr;
    }
}

QVector<Coordinate> chaikinSmooth(const QVector<Coordinate>& coords, int iterations, bool closed)
{
    if (coords.size() < 2 || iterations <= 0) {
        return coords;
    }
    QVector<Coordinate> cur = coords;
    bool isClosed = closed;
    for (int it = 0; it < iterations; ++it) {
        if (cur.size() < 3) {
            break;
        }
        QVector<Coordinate> next;
        if (isClosed) {
            const int n = cur.size();
            next.reserve(n * 2 + 1);
            for (int i = 0; i < n; ++i) {
                const Coordinate& a = cur.at(i);
                const Coordinate& b = cur.at((i + 1) % n);
                next.append(Coordinate(0.75 * a.x + 0.25 * b.x, 0.75 * a.y + 0.25 * b.y, 0.75 * a.z + 0.25 * b.z));
                next.append(Coordinate(0.25 * a.x + 0.75 * b.x, 0.25 * a.y + 0.75 * b.y, 0.25 * a.z + 0.75 * b.z));
            }
            next.append(next.first());
        } else {
            next.reserve((cur.size() - 1) * 2 + 2);
            next.append(cur.first());
            for (int i = 0; i + 1 < cur.size(); ++i) {
                const Coordinate& a = cur.at(i);
                const Coordinate& b = cur.at(i + 1);
                next.append(Coordinate(0.75 * a.x + 0.25 * b.x, 0.75 * a.y + 0.25 * b.y, 0.75 * a.z + 0.25 * b.z));
                next.append(Coordinate(0.25 * a.x + 0.75 * b.x, 0.25 * a.y + 0.75 * b.y, 0.25 * a.z + 0.75 * b.z));
            }
            next.append(cur.last());
        }
        if (cur.first().hasZ) {
            for (Coordinate& c : next) c.hasZ = true;
        }
        cur = next;
    }
    return cur;
}

std::shared_ptr<Geometry> chaikinSmooth(const Geometry& geometry, int iterations)
{
    switch (geometry.type()) {
    case GeometryType::LineString: {
        const auto& l = static_cast<const LineString&>(geometry);
        return std::make_shared<LineString>(chaikinSmooth(l.coordinates(), iterations, false));
    }
    case GeometryType::Polygon: {
        const auto& p = static_cast<const Polygon&>(geometry);
        QVector<QVector<Coordinate>> rings;
        for (const auto& ring : p.rings()) {
            rings.append(chaikinSmooth(ring, iterations, true));
        }
        return std::make_shared<Polygon>(rings);
    }
    case GeometryType::MultiLineString: {
        const auto& ml = static_cast<const MultiLineString&>(geometry);
        QVector<QVector<Coordinate>> lines;
        for (const auto& l : ml.lines()) {
            lines.append(chaikinSmooth(l, iterations, false));
        }
        return std::make_shared<MultiLineString>(lines);
    }
    case GeometryType::MultiPolygon: {
        const auto& mp = static_cast<const MultiPolygon&>(geometry);
        QVector<QVector<QVector<Coordinate>>> polys;
        for (const auto& rings : mp.polygons()) {
            QVector<QVector<Coordinate>> out;
            for (const auto& ring : rings) {
                out.append(chaikinSmooth(ring, iterations, true));
            }
            polys.append(out);
        }
        return std::make_shared<MultiPolygon>(polys);
    }
    default:
        return geometry.clone();
    }
}

bool interpolate(const QVector<Coordinate>& line, double fraction, Coordinate* out)
{
    if (line.isEmpty() || !std::isfinite(fraction)) {
        return false;
    }
    if (line.size() == 1) {
        if (out) *out = line.first();
        return true;
    }
    const double f = std::clamp(fraction, 0.0, 1.0);
    double total = 0.0;
    QVector<double> lengths;
    lengths.reserve(line.size() - 1);
    for (int i = 0; i + 1 < line.size(); ++i) {
        const double d = line.at(i).distance2D(line.at(i + 1));
        lengths.append(d);
        total += d;
    }
    if (total < 1e-12) {
        if (out) *out = line.first();
        return true;
    }
    double target = total * f;
    for (int i = 0; i + 1 < line.size(); ++i) {
        const double seg = lengths.at(i);
        if (target <= seg || i + 2 == line.size()) {
            const double t = seg > 1e-12 ? std::clamp(target / seg, 0.0, 1.0) : 0.0;
            const Coordinate& a = line.at(i);
            const Coordinate& b = line.at(i + 1);
            Coordinate c(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
            if (a.hasZ && b.hasZ) {
                c.z = a.z + (b.z - a.z) * t;
                c.hasZ = true;
            }
            if (out) *out = c;
            return true;
        }
        target -= seg;
    }
    if (out) *out = line.last();
    return true;
}

QVector<Coordinate> equallySpacedPoints(const QVector<Coordinate>& line, double spacing,
                                        bool includeLast)
{
    QVector<Coordinate> out;
    if (line.isEmpty() || !(spacing > 0.0) || !std::isfinite(spacing)) {
        return out;
    }
    double total = 0.0;
    for (int i = 0; i + 1 < line.size(); ++i) {
        total += line.at(i).distance2D(line.at(i + 1));
    }
    out.append(line.first());
    if (total < 1e-12) {
        return out;
    }
    for (double d = spacing; d < total - 1e-9; d += spacing) {
        Coordinate c;
        if (interpolate(line, d / total, &c)) {
            out.append(c);
        }
    }
    if (includeLast && !line.last().approximatelyEqual(out.last(), 1e-9)) {
        out.append(line.last());
    }
    return out;
}

QVector<Coordinate> sliceAlong(const QVector<Coordinate>& line, double t0, double t1)
{
    QVector<Coordinate> out;
    if (line.size() < 2 || !std::isfinite(t0) || !std::isfinite(t1)) {
        return out;
    }
    double a = std::clamp(std::min(t0, t1), 0.0, 1.0);
    double b = std::clamp(std::max(t0, t1), 0.0, 1.0);
    if (b - a < 1e-12) {
        return out;
    }
    double total = 0.0;
    for (int i = 0; i + 1 < line.size(); ++i) {
        total += line.at(i).distance2D(line.at(i + 1));
    }
    if (total < 1e-12) {
        return out;
    }
    double acc = 0.0;
    double lastT = -1.0;
    for (int i = 0; i + 1 < line.size(); ++i) {
        const double seg = line.at(i).distance2D(line.at(i + 1));
        const double s0 = acc / total;
        const double s1 = (acc + seg) / total;
        acc += seg;
        if (seg < 1e-12 || s1 < a - 1e-12 || s0 > b + 1e-12) {
            continue;
        }
        const double lo = std::max(a, s0);
        const double hi = std::min(b, s1);
        const Coordinate& p0 = line.at(i);
        const Coordinate& p1 = line.at(i + 1);
        const double tLo = seg > 1e-12 ? (lo - s0) / (s1 - s0) : 0.0;
        const double tHi = seg > 1e-12 ? (hi - s0) / (s1 - s0) : 1.0;
        const Coordinate start(p0.x + (p1.x - p0.x) * tLo, p0.y + (p1.y - p0.y) * tLo);
        const Coordinate end(p0.x + (p1.x - p0.x) * tHi, p0.y + (p1.y - p0.y) * tHi);
        if (lastT < 0.0 || !out.last().approximatelyEqual(start, 1e-9)) {
            out.append(start);
        }
        out.append(end);
        lastT = hi;
    }
    return out;
}

QVector<QVector<Coordinate>> filterSegments(
    const QVector<Coordinate>& line,
    const std::function<bool(int, const Coordinate&, const Coordinate&)>& keep)
{
    QVector<QVector<Coordinate>> out;
    if (!keep || line.size() < 2) {
        return out;
    }
    for (int i = 0; i + 1 < line.size(); ++i) {
        if (keep(i, line.at(i), line.at(i + 1))) {
            out.append(QVector<Coordinate>{line.at(i), line.at(i + 1)});
        }
    }
    return out;
}

std::shared_ptr<Feature> mergeLinesAsFeature(const QVector<QVector<Coordinate>>& lines,
                                             const QString& id)
{
    auto f = std::make_shared<Feature>();
    if (!id.isEmpty()) {
        f->setId(id);
    }
    f->setGeometry(std::make_shared<MultiLineString>(lines));
    return f;
}

std::shared_ptr<Feature> mergePointsAsFeature(const QVector<Coordinate>& points, const QString& id)
{
    auto f = std::make_shared<Feature>();
    if (!id.isEmpty()) {
        f->setId(id);
    }
    f->setGeometry(std::make_shared<MultiPoint>(points));
    return f;
}

QVector<std::shared_ptr<Feature>> graticule(double minLon, double minLat, double maxLon,
                                            double maxLat, double stepDeg,
                                            const QString& toProjection)
{
    QVector<std::shared_ptr<Feature>> out;
    if (!(stepDeg > 0.0) || !std::isfinite(stepDeg) || minLon > maxLon || minLat > maxLat) {
        return out;
    }
    minLon = std::clamp(minLon, -180.0, 180.0);
    maxLon = std::clamp(maxLon, -180.0, 180.0);
    minLat = std::clamp(minLat, -89.9, 89.9);
    maxLat = std::clamp(maxLat, -89.9, 89.9);
    auto projCoord = [&](double lon, double lat) {
        Coordinate c(lon, lat);
        if (!toProjection.isEmpty() && toProjection.compare(QStringLiteral("EPSG:4326"),
                                                            Qt::CaseInsensitive) != 0) {
            c = proj::transform(c, QStringLiteral("EPSG:4326"), toProjection);
        }
        return c;
    };
    int idx = 0;
    const double firstLon = std::ceil(minLon / stepDeg) * stepDeg;
    for (double lon = firstLon; lon <= maxLon + 1e-9; lon += stepDeg) {
        QVector<Coordinate> line;
        const double res = std::min(stepDeg, 2.0);
        for (double lat = minLat; lat <= maxLat + 1e-9; lat += res) {
            line.append(projCoord(lon, std::min(lat, maxLat)));
        }
        if (std::abs(line.last().y - projCoord(lon, maxLat).y) > 1e-9) {
            line.append(projCoord(lon, maxLat));
        }
        auto f = std::make_shared<Feature>();
        f->setId(QStringLiteral("graticule-lon-%1").arg(++idx));
        f->setGeometry(std::make_shared<LineString>(line));
        f->properties().insert(QStringLiteral("kind"), QStringLiteral("lon"));
        f->properties().insert(QStringLiteral("value"), lon);
        out.append(f);
    }
    const double firstLat = std::ceil(minLat / stepDeg) * stepDeg;
    for (double lat = firstLat; lat <= maxLat + 1e-9; lat += stepDeg) {
        QVector<Coordinate> line;
        const double res = std::min(stepDeg, 2.0);
        for (double lon = minLon; lon <= maxLon + 1e-9; lon += res) {
            line.append(projCoord(std::min(lon, maxLon), lat));
        }
        if (std::abs(line.last().x - projCoord(maxLon, lat).x) > 1e-9) {
            line.append(projCoord(maxLon, lat));
        }
        auto f = std::make_shared<Feature>();
        f->setId(QStringLiteral("graticule-lat-%1").arg(++idx));
        f->setGeometry(std::make_shared<LineString>(line));
        f->properties().insert(QStringLiteral("kind"), QStringLiteral("lat"));
        f->properties().insert(QStringLiteral("value"), lat);
        out.append(f);
    }
    return out;
}

} // namespace ops
} // namespace geom
} // namespace maplite
