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
        QVector<QVector<Coordinate>> rings;
        for (const QJsonValue& ringVal : coords) {
            rings.push_back(readLineCoords(ringVal.toArray()));
        }
        auto poly = std::make_shared<geom::Polygon>(rings);
        poly->closeRings();
        return poly;
    }
    if (type == QLatin1String("MultiPoint") || type == QLatin1String("MultiLineString")
        || type == QLatin1String("MultiPolygon") || type == QLatin1String("GeometryCollection")) {
        // v1: not fully expanded; treat as empty geometry collection substitute (null).
        return nullptr;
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
        QJsonArray coords;
        for (const Coordinate& c : static_cast<const geom::LineString&>(g).coordinates()) {
            coords.append(writePosition(c));
        }
        obj.insert(QStringLiteral("coordinates"), coords);
        break;
    }
    case GeometryType::Polygon: {
        obj.insert(QStringLiteral("type"), QStringLiteral("Polygon"));
        QJsonArray rings;
        for (const QVector<Coordinate>& ring : static_cast<const geom::Polygon&>(g).rings()) {
            QJsonArray coords;
            for (const Coordinate& c : ring) {
                coords.append(writePosition(c));
            }
            rings.append(coords);
        }
        obj.insert(QStringLiteral("coordinates"), rings);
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
