#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/core/Projection.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace maplite {
namespace format {
namespace {

Coordinate readPosition(const QJsonArray& arr)
{
    Coordinate c;
    if (arr.size() >= 2) {
        c.x = arr.at(0).toDouble();
        c.y = arr.at(1).toDouble();
    }
    if (arr.size() >= 3) {
        c.z = arr.at(2).toDouble();
        c.hasZ = true;
    }
    return c;
}

QJsonArray writePosition(const Coordinate& c)
{
    QJsonArray arr;
    arr.append(c.x);
    arr.append(c.y);
    if (c.hasZ) {
        arr.append(c.z);
    }
    return arr;
}

QVector<Coordinate> readLineCoords(const QJsonArray& arr)
{
    QVector<Coordinate> coords;
    coords.reserve(arr.size());
    for (const QJsonValue& v : arr) {
        coords.push_back(readPosition(v.toArray()));
    }
    return coords;
}

QVector<QVector<Coordinate>> readPolygonRings(const QJsonArray& arr)
{
    QVector<QVector<Coordinate>> rings;
    for (const QJsonValue& ringVal : arr) {
        rings.push_back(readLineCoords(ringVal.toArray()));
    }
    return rings;
}

std::shared_ptr<geom::Geometry> readGeometryObject(const QJsonObject& obj);

std::shared_ptr<geom::Geometry> readGeometryObject(const QJsonObject& obj)
{
    const QString type = obj.value(QStringLiteral("type")).toString();
    const QJsonArray coords = obj.value(QStringLiteral("coordinates")).toArray();

    if (type == QLatin1String("Point")) {
        return std::make_shared<geom::Point>(readPosition(coords));
    }
    if (type == QLatin1String("LineString")) {
        return std::make_shared<geom::LineString>(readLineCoords(coords));
    }
    if (type == QLatin1String("Polygon")) {
        auto poly = std::make_shared<geom::Polygon>(readPolygonRings(coords));
        poly->closeRings();
        return poly;
    }
    if (type == QLatin1String("MultiPoint")) {
        QVector<Coordinate> pts;
        for (const QJsonValue& v : coords) {
            pts.push_back(readPosition(v.toArray()));
        }
        return std::make_shared<geom::MultiPoint>(pts);
    }
    if (type == QLatin1String("MultiLineString")) {
        QVector<QVector<Coordinate>> lines;
        for (const QJsonValue& v : coords) {
            lines.push_back(readLineCoords(v.toArray()));
        }
        return std::make_shared<geom::MultiLineString>(lines);
    }
    if (type == QLatin1String("MultiPolygon")) {
        QVector<QVector<QVector<Coordinate>>> polys;
        for (const QJsonValue& v : coords) {
            auto rings = readPolygonRings(v.toArray());
            geom::Polygon tmp(rings);
            tmp.closeRings();
            polys.push_back(tmp.rings());
        }
        return std::make_shared<geom::MultiPolygon>(polys);
    }
    if (type == QLatin1String("GeometryCollection")) {
        QVector<std::shared_ptr<geom::Geometry>> geoms;
        const QJsonArray arr = obj.value(QStringLiteral("geometries")).toArray();
        for (const QJsonValue& v : arr) {
            if (!v.isObject()) {
                continue;
            }
            auto g = readGeometryObject(v.toObject());
            if (g) {
                geoms.push_back(g);
            }
        }
        return std::make_shared<geom::GeometryCollection>(geoms);
    }
    return nullptr;
}

void transformGeometry(geom::Geometry* g, const GeoJsonReadOptions& options)
{
    if (!g) {
        return;
    }
    if (options.featureProjection.isEmpty()
        || options.dataProjection.compare(options.featureProjection, Qt::CaseInsensitive) == 0) {
        return;
    }
    g->transform(options.dataProjection, options.featureProjection);
}

QJsonArray writeLineCoords(const QVector<Coordinate>& coords)
{
    QJsonArray arr;
    for (const Coordinate& c : coords) {
        arr.append(writePosition(c));
    }
    return arr;
}

QJsonArray writePolygonRings(const QVector<QVector<Coordinate>>& rings)
{
    QJsonArray arr;
    for (const QVector<Coordinate>& ring : rings) {
        arr.append(writeLineCoords(ring));
    }
    return arr;
}

QJsonObject writeGeometryObject(const geom::Geometry& g)
{
    QJsonObject obj;
    switch (g.type()) {
    case GeometryType::Point: {
        obj.insert(QStringLiteral("type"), QStringLiteral("Point"));
        const auto& p = static_cast<const geom::Point&>(g);
        obj.insert(QStringLiteral("coordinates"), writePosition(p.coordinate()));
        break;
    }
    case GeometryType::LineString: {
        obj.insert(QStringLiteral("type"), QStringLiteral("LineString"));
        obj.insert(QStringLiteral("coordinates"),
                   writeLineCoords(static_cast<const geom::LineString&>(g).coordinates()));
        break;
    }
    case GeometryType::Polygon: {
        obj.insert(QStringLiteral("type"), QStringLiteral("Polygon"));
        obj.insert(QStringLiteral("coordinates"),
                   writePolygonRings(static_cast<const geom::Polygon&>(g).rings()));
        break;
    }
    case GeometryType::MultiPoint: {
        obj.insert(QStringLiteral("type"), QStringLiteral("MultiPoint"));
        obj.insert(QStringLiteral("coordinates"),
                   writeLineCoords(static_cast<const geom::MultiPoint&>(g).coordinates()));
        break;
    }
    case GeometryType::MultiLineString: {
        obj.insert(QStringLiteral("type"), QStringLiteral("MultiLineString"));
        QJsonArray lines;
        for (const QVector<Coordinate>& line : static_cast<const geom::MultiLineString&>(g).lines()) {
            lines.append(writeLineCoords(line));
        }
        obj.insert(QStringLiteral("coordinates"), lines);
        break;
    }
    case GeometryType::MultiPolygon: {
        obj.insert(QStringLiteral("type"), QStringLiteral("MultiPolygon"));
        QJsonArray polys;
        for (const auto& rings : static_cast<const geom::MultiPolygon&>(g).polygons()) {
            polys.append(writePolygonRings(rings));
        }
        obj.insert(QStringLiteral("coordinates"), polys);
        break;
    }
    case GeometryType::GeometryCollection: {
        obj.insert(QStringLiteral("type"), QStringLiteral("GeometryCollection"));
        QJsonArray geoms;
        for (const auto& child : static_cast<const geom::GeometryCollection&>(g).geometries()) {
            if (child) {
                geoms.append(writeGeometryObject(*child));
            }
        }
        obj.insert(QStringLiteral("geometries"), geoms);
        break;
    }
    case GeometryType::Circle: {
        // GeoJSON has no Circle; emit a Point at the center.
        obj.insert(QStringLiteral("type"), QStringLiteral("Point"));
        const auto& c = static_cast<const geom::Circle&>(g);
        obj.insert(QStringLiteral("coordinates"), writePosition(c.center()));
        break;
    }
    default:
        obj.insert(QStringLiteral("type"), QStringLiteral("Point"));
        obj.insert(QStringLiteral("coordinates"), QJsonArray{0, 0});
        break;
    }
    return obj;
}

std::shared_ptr<Feature> readFeatureObject(const QJsonObject& obj, const GeoJsonReadOptions& options)
{
    auto feature = std::make_shared<Feature>();
    const QJsonValue idVal = obj.value(QStringLiteral("id"));
    if (idVal.isString()) {
        feature->setId(idVal.toString());
    } else if (idVal.isDouble()) {
        feature->setId(QString::number(idVal.toDouble()));
    } else {
        feature->setId(QUuid::createUuid().toString(QUuid::WithoutBraces));
    }

    const QJsonObject geomObj = obj.value(QStringLiteral("geometry")).toObject();
    auto geometry = readGeometryObject(geomObj);
    if (geometry) {
        transformGeometry(geometry.get(), options);
        feature->setGeometry(geometry);
    }
    feature->setProperties(obj.value(QStringLiteral("properties")).toObject().toVariantMap());
    return feature;
}

} // namespace

QVector<std::shared_ptr<Feature>> GeoJsonFormat::readFeatures(const QString& json,
                                                              const GeoJsonReadOptions& options) const
{
    return readFeatures(json.toUtf8(), options);
}

QVector<std::shared_ptr<Feature>> GeoJsonFormat::readFeatures(const QByteArray& json,
                                                              const GeoJsonReadOptions& options) const
{
    QVector<std::shared_ptr<Feature>> out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || doc.isNull()) {
        return out;
    }

    if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        const QString type = obj.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("FeatureCollection")) {
            const QJsonArray features = obj.value(QStringLiteral("features")).toArray();
            for (const QJsonValue& v : features) {
                if (v.isObject()) {
                    out.push_back(readFeatureObject(v.toObject(), options));
                }
            }
            return out;
        }
        if (type == QLatin1String("Feature")) {
            out.push_back(readFeatureObject(obj, options));
            return out;
        }
        // Bare geometry
        auto g = readGeometryObject(obj);
        if (g) {
            transformGeometry(g.get(), options);
            auto f = std::make_shared<Feature>(QUuid::createUuid().toString(QUuid::WithoutBraces), g);
            out.push_back(f);
        }
        return out;
    }
    return out;
}

std::shared_ptr<geom::Geometry> GeoJsonFormat::readGeometry(const QByteArray& json,
                                                            const GeoJsonReadOptions& options) const
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return nullptr;
    }
    auto g = readGeometryObject(doc.object());
    if (g) {
        transformGeometry(g.get(), options);
    }
    return g;
}

QByteArray GeoJsonFormat::writeFeatures(const QVector<std::shared_ptr<Feature>>& features,
                                        const GeoJsonReadOptions& options) const
{
    QJsonArray featureArr;
    for (const auto& feature : features) {
        if (!feature) {
            continue;
        }
        QJsonObject obj;
        obj.insert(QStringLiteral("type"), QStringLiteral("Feature"));
        if (!feature->id().isEmpty()) {
            obj.insert(QStringLiteral("id"), feature->id());
        }
        obj.insert(QStringLiteral("properties"), QJsonObject::fromVariantMap(feature->properties()));

        if (feature->geometry()) {
            auto clone = feature->geometry()->clone();
            // Convert back to dataProjection for export.
            if (!options.featureProjection.isEmpty()
                && options.featureProjection.compare(options.dataProjection, Qt::CaseInsensitive) != 0) {
                clone->transform(options.featureProjection, options.dataProjection);
            }
            obj.insert(QStringLiteral("geometry"), writeGeometryObject(*clone));
        } else {
            obj.insert(QStringLiteral("geometry"), QJsonValue::Null);
        }
        featureArr.append(obj);
    }

    QJsonObject root;
    root.insert(QStringLiteral("type"), QStringLiteral("FeatureCollection"));
    root.insert(QStringLiteral("features"), featureArr);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

} // namespace format
} // namespace maplite
