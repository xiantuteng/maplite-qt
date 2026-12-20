#pragma once

#include "qtopenlayers/core/Coordinate.h"
#include "qtopenlayers/core/Extent.h"
#include "qtopenlayers/core/Types.h"

#include <QString>
#include <QVector>
#include <memory>

namespace ol {
namespace geom {

class Geometry {
public:
    virtual ~Geometry() = default;
    virtual GeometryType type() const = 0;
    virtual Extent extent() const = 0;
    virtual std::unique_ptr<Geometry> clone() const = 0;
    virtual void transform(const QString& fromCode, const QString& toCode) = 0;
};

class Point : public Geometry {
public:
    Point() = default;
    explicit Point(Coordinate c) : coordinate_(std::move(c)) {}
    Point(double x, double y) : coordinate_(x, y) {}
    Point(double x, double y, double z) : coordinate_(x, y, z) {}

    GeometryType type() const override { return GeometryType::Point; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;

    const Coordinate& coordinate() const { return coordinate_; }
    void setCoordinate(Coordinate c) { coordinate_ = std::move(c); }

private:
    Coordinate coordinate_;
};

class LineString : public Geometry {
public:
    LineString() = default;
    explicit LineString(QVector<Coordinate> coords) : coordinates_(std::move(coords)) {}

    GeometryType type() const override { return GeometryType::LineString; }
    Extent extent() const override;
    std::unique_ptr<Geometry> clone() const override;
    void transform(const QString& fromCode, const QString& toCode) override;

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

    const QVector<QVector<Coordinate>>& rings() const { return rings_; }
    void setRings(QVector<QVector<Coordinate>> rings) { rings_ = std::move(rings); }

    /** Ensure each ring is closed (first == last). */
    void closeRings();

    /**
     * Ear-clipping triangulation of the exterior ring only (holes ignored for v1).
     * Returns index triples into the exterior ring vertex list (without duplicated closing vertex).
     */
    QVector<int> triangulate() const;

private:
    QVector<QVector<Coordinate>> rings_;
};

/** Signed area of a ring (positive = CCW in screen/math coords with y up). */
double signedArea(const QVector<Coordinate>& ring);

} // namespace geom
} // namespace ol
