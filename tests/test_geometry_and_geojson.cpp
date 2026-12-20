#include "qtopenlayers/core/Projection.h"
#include "qtopenlayers/feature/Feature.h"
#include "qtopenlayers/feature/GeoJsonFormat.h"
#include "qtopenlayers/geom/Geometry.h"
#include "qtopenlayers/source/VectorSource.h"

#include <QtTest>
#include <cmath>

using namespace ol;

class TestGeometryAndGeoJson : public QObject {
    Q_OBJECT
private slots:
    void pointLinePolygonBasics();
    void polygonTriangulate();
    void geoJsonFeatureCollectionRoundTrip();
    void geoJsonInvalidInput();
    void vectorSourceExtentQuery();
};

void TestGeometryAndGeoJson::pointLinePolygonBasics()
{
    geom::Point p(116.4, 39.9, 50.0);
    QCOMPARE(p.type(), GeometryType::Point);
    QVERIFY(p.coordinate().hasZ);
    QCOMPARE(p.coordinate().z, 50.0);
    QVERIFY(p.extent().contains(116.4, 39.9));

    geom::LineString line({Coordinate(0, 0), Coordinate(10, 0), Coordinate(10, 5, 2.0)});
    QCOMPARE(line.type(), GeometryType::LineString);
    QVERIFY(line.coordinates().last().hasZ);
    QVERIFY(line.extent().approximatelyEqual(Extent(0, 0, 10, 5)));

    QVector<Coordinate> ring = {
        Coordinate(0, 0), Coordinate(4, 0), Coordinate(4, 3), Coordinate(0, 3), Coordinate(0, 0)
    };
    geom::Polygon poly({ring});
    QCOMPARE(poly.type(), GeometryType::Polygon);
    QVERIFY(std::abs(geom::signedArea(poly.rings().first()) - 12.0) < 1e-9);

    auto clone = poly.clone();
    QVERIFY(clone);
    QCOMPARE(clone->type(), GeometryType::Polygon);
}

void TestGeometryAndGeoJson::polygonTriangulate()
{
    QVector<Coordinate> ring = {
        Coordinate(0, 0), Coordinate(4, 0), Coordinate(4, 3), Coordinate(0, 3), Coordinate(0, 0)
    };
    geom::Polygon poly({ring});
    const QVector<int> idx = poly.triangulate();
    QCOMPARE(idx.size() % 3, 0);
    QVERIFY(idx.size() >= 6); // rectangle -> 2 triangles
}

void TestGeometryAndGeoJson::geoJsonFeatureCollectionRoundTrip()
{
    const char* json = R"({
      "type":"FeatureCollection",
      "features":[
        {"type":"Feature","id":"p1","properties":{"name":"A","n":1},
         "geometry":{"type":"Point","coordinates":[116.4,39.9,12]}},
        {"type":"Feature","id":"l1","properties":{"name":"road"},
         "geometry":{"type":"LineString","coordinates":[[116.4,39.9],[116.5,40.0]]}},
        {"type":"Feature","id":"a1","properties":{"kind":"park"},
         "geometry":{"type":"Polygon","coordinates":[[[116.4,39.9],[116.5,39.9],[116.5,40.0],[116.4,40.0],[116.4,39.9]]]}}
      ]
    })";

    format::GeoJsonFormat fmt;
    format::GeoJsonReadOptions opt;
    opt.dataProjection = QStringLiteral("EPSG:4326");
    opt.featureProjection = QStringLiteral("EPSG:3857");

    const auto features = fmt.readFeatures(QByteArray(json), opt);
    QCOMPARE(features.size(), 3);
    QVERIFY(features[0]->geometry());
    QCOMPARE(features[0]->geometry()->type(), GeometryType::Point);
    QCOMPARE(features[0]->property(QStringLiteral("name")).toString(), QStringLiteral("A"));

    // Point should be projected to mercator.
    const auto* pt = static_cast<geom::Point*>(features[0]->geometry().get());
    const Coordinate expected = proj::fromLonLat(116.4, 39.9, 12.0, true);
    QVERIFY(std::abs(pt->coordinate().x - expected.x) < 1e-3);
    QVERIFY(std::abs(pt->coordinate().y - expected.y) < 1e-3);
    QVERIFY(pt->coordinate().hasZ);
    QCOMPARE(pt->coordinate().z, 12.0);

    const QByteArray out = fmt.writeFeatures(features, opt);
    const auto back = fmt.readFeatures(out, opt);
    QCOMPARE(back.size(), 3);
}

void TestGeometryAndGeoJson::geoJsonInvalidInput()
{
    format::GeoJsonFormat fmt;
    QVERIFY(fmt.readFeatures(QByteArray("{not-json")).isEmpty());
    QVERIFY(fmt.readFeatures(QByteArray("null")).isEmpty());
    QVERIFY(fmt.readGeometry(QByteArray("{\"type\":\"Nope\"}")) == nullptr);
}

void TestGeometryAndGeoJson::vectorSourceExtentQuery()
{
    source::VectorSource src;
    auto f1 = std::make_shared<Feature>(
        QStringLiteral("a"),
        std::make_shared<geom::Point>(0, 0));
    auto f2 = std::make_shared<Feature>(
        QStringLiteral("b"),
        std::make_shared<geom::Point>(100, 100));
    src.addFeature(f1);
    src.addFeature(f2);
    QCOMPARE(src.count(), 2);

    const auto hit = src.getFeaturesInExtent(Extent(-1, -1, 1, 1));
    QCOMPARE(hit.size(), 1);
    QCOMPARE(hit.first()->id(), QStringLiteral("a"));

    QVERIFY(src.removeFeature(QStringLiteral("a")));
    QCOMPARE(src.count(), 1);
    src.clear();
    QCOMPARE(src.count(), 0);
}

QTEST_MAIN(TestGeometryAndGeoJson)
#include "test_geometry_and_geojson.moc"
