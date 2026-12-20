#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"

#include <QString>
#include <QVector>
#include <memory>

namespace maplite {
namespace geom {

class Geometry {
public:
    virtual ~Geometry() = default;
    virtual GeometryType type() const = 0;
    virtual Extent extent() const = 0;
    virtual std::unique_ptr<Geometry> clone() const = 0;
    virtual void transform(const QString& fromCode, const QString& toCode) = 0;
    virtual bool intersectsExtent(const Extent& ext) const;
    /** 到查询点的最近点；空几何返回无效坐标（NaN）。 */
    virtual Coordinate closestPoint(const Coordinate& c) const;
    /** 几何是否为空（无有效坐标）。 */
    virtual bool isEmpty() const;
};

class Point : public Geometry {
public:
    Point() = default;
    explicit Point(Coordinate c) : coordinate_(std::move(c)) {}
    Point(double x, double y) : coordinate_(x, y) {}
    Point(double x, double y, double z) : coordinate_(x, y, z) {}

    /** 构造 POINT EMPTY，保留空语义且不占用 (0, 0)。 */
    static Point empty()
    {
        Point p;
        p.empty_ = true;
        return p;
    }

    GeometryType type() const override { return GeometryType::Point; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override { return empty_; }

    const Coordinate& coordinate() const { return coordinate_; }
    void setCoordinate(Coordinate c)
    {
        coordinate_ = std::move(c);
        empty_ = false;
    }
    void setEmpty(bool empty) { empty_ = empty; }

private:
    Coordinate coordinate_;
    bool empty_ = false;
};

class LineString : public Geometry {
public:
    LineString() = default;
    explicit LineString(QVector<Coordinate> coords) : coordinates_(std::move(coords)) {}

    GeometryType type() const override { return GeometryType::LineString; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override { return coordinates_.isEmpty(); }

    const QVector<Coordinate>& coordinates() const { return coordinates_; }
    void setCoordinates(QVector<Coordinate> coords) { coordinates_ = std::move(coords); }
    void append(const Coordinate& c) { coordinates_.push_back(c); }

private:
    QVector<Coordinate> coordinates_;
};

class Polygon : public Geometry {
public:
    Polygon() = default;
    /** rings[0] = exterior, rings[1..] = holes. Rings should be closed. */
    explicit Polygon(QVector<QVector<Coordinate>> rings) : rings_(std::move(rings)) {}

    GeometryType type() const override { return GeometryType::Polygon; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override { return rings_.isEmpty() || rings_.first().isEmpty(); }

    const QVector<QVector<Coordinate>>& rings() const { return rings_; }
    void setRings(QVector<QVector<Coordinate>> rings) { rings_ = std::move(rings); }

    /** Ensure each ring is closed (first == last). */
    void closeRings();

    /**
     * Ear-clipping triangulation of the exterior ring only (holes ignored for v1).
     * Returns index triples into the exterior ring vertex list (without duplicated closing vertex).
     */
    QVector<int> triangulate() const;

    /** True if `c` lies inside the exterior ring and outside every hole. */
    bool contains(const Coordinate& c) const;

private:
    QVector<QVector<Coordinate>> rings_;
};

class MultiPoint : public Geometry {
public:
    MultiPoint() = default;
    explicit MultiPoint(QVector<Coordinate> coords) : coordinates_(std::move(coords)) {}

    GeometryType type() const override { return GeometryType::MultiPoint; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override { return coordinates_.isEmpty(); }

    const QVector<Coordinate>& coordinates() const { return coordinates_; }
    void setCoordinates(QVector<Coordinate> coords) { coordinates_ = std::move(coords); }

private:
    QVector<Coordinate> coordinates_;
};

class MultiLineString : public Geometry {
public:
    MultiLineString() = default;
    explicit MultiLineString(QVector<QVector<Coordinate>> lines) : lines_(std::move(lines)) {}

    GeometryType type() const override { return GeometryType::MultiLineString; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override { return lines_.isEmpty(); }

    const QVector<QVector<Coordinate>>& lines() const { return lines_; }
    void setLines(QVector<QVector<Coordinate>> lines) { lines_ = std::move(lines); }

private:
    QVector<QVector<Coordinate>> lines_;
};

class MultiPolygon : public Geometry {
public:
    MultiPolygon() = default;
    explicit MultiPolygon(QVector<QVector<QVector<Coordinate>>> polygons)
        : polygons_(std::move(polygons))
    {
    }

    GeometryType type() const override { return GeometryType::MultiPolygon; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override { return polygons_.isEmpty(); }

    const QVector<QVector<QVector<Coordinate>>>& polygons() const { return polygons_; }
    void setPolygons(QVector<QVector<QVector<Coordinate>>> polygons) { polygons_ = std::move(polygons); }

private:
    QVector<QVector<QVector<Coordinate>>> polygons_;
};

class Circle : public Geometry {
public:
    Circle() = default;
    Circle(Coordinate center, double radius) : center_(std::move(center)), radius_(radius) {}
    Circle(double x, double y, double radius) : center_(x, y), radius_(radius) {}

    GeometryType type() const override { return GeometryType::Circle; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override;

    const Coordinate& center() const { return center_; }
    void setCenter(Coordinate c) { center_ = std::move(c); }
    double radius() const { return radius_; }
    void setRadius(double r) { radius_ = r; }

private:
    Coordinate center_;
    double radius_ = 0.0;
};

class GeometryCollection : public Geometry {
public:
    GeometryCollection() = default;
    explicit GeometryCollection(QVector<std::shared_ptr<Geometry>> geometries)
        : geometries_(std::move(geometries))
    {
    }

    GeometryType type() const override { return GeometryType::GeometryCollection; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;
    bool intersectsExtent(const Extent& ext) const override;
    Coordinate closestPoint(const Coordinate& c) const override;
    bool isEmpty() const override { return geometries_.isEmpty(); }

    const QVector<std::shared_ptr<Geometry>>& geometries() const { return geometries_; }
    void setGeometries(QVector<std::shared_ptr<Geometry>> geometries)
    {
        geometries_ = std::move(geometries);
    }
    void addGeometry(std::shared_ptr<Geometry> g) { geometries_.push_back(std::move(g)); }

private:
    QVector<std::shared_ptr<Geometry>> geometries_;
};

/** Signed area of a ring (positive = CCW in screen/math coords with y up). */
double signedArea(const QVector<Coordinate>& ring);

/** Closest point on segment ab to p. */
Coordinate closestPointOnSegment(const Coordinate& p, const Coordinate& a, const Coordinate& b);

/** Even-odd point-in-ring test. */
bool pointInRing(const Coordinate& p, const QVector<Coordinate>& ring);

} // namespace geom
} // namespace maplite
