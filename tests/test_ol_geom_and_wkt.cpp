#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/format/WktFormat.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/VectorSource.h"

#include <QtTest>
#include <cmath>

using namespace maplite;

class TestOlGeomAndWkt : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void multiAndCircleAndCollection();
    void intersectsExtentAndClosestPoint();
    void geoJsonMultiAndCollectionRoundTrip();
    void wktRoundTripAllTypes();
    void wktInvalidAndZAndProjection();
    void wktCoordinateSeparatorAndDimension();
    void wktEmptyRoundTrip();
    void wktDeepNestingRejected();
    void emptyClosestPointAndNoFalseHit();
    void wktExactCoordinateHoleDimensionRoundTrip();
};

void TestOlGeomAndWkt::initTestCase()
{
    qt::registerMetaTypes();
    proj::ProjectionRegistry::instance().ensureBuiltIns();
}

void TestOlGeomAndWkt::multiAndCircleAndCollection()
{
    geom::MultiPoint mp({Coordinate(0, 0), Coordinate(10, 5)});
    QCOMPARE(mp.type(), GeometryType::MultiPoint);
    QVERIFY(mp.extent().approximatelyEqual(Extent(0, 0, 10, 5)));

    geom::MultiLineString ml({{Coordinate(0, 0), Coordinate(1, 0)}, {Coordinate(2, 2), Coordinate(3, 4)}});
    QCOMPARE(ml.type(), GeometryType::MultiLineString);
    QVERIFY(ml.extent().contains(3, 4));

    QVector<Coordinate> ring = {Coordinate(0, 0), Coordinate(4, 0), Coordinate(4, 3), Coordinate(0, 3), Coordinate(0, 0)};
    geom::MultiPolygon mpg({{ring}});
    QCOMPARE(mpg.type(), GeometryType::MultiPolygon);

    geom::Circle circle(Coordinate(5, 5), 2.0);
    QCOMPARE(circle.type(), GeometryType::Circle);
    QVERIFY(circle.extent().approximatelyEqual(Extent(3, 3, 7, 7)));
    QVERIFY(circle.intersectsExtent(Extent(6, 6, 10, 10)));
    QVERIFY(!circle.intersectsExtent(Extent(20, 20, 21, 21)));

    auto coll = std::make_shared<geom::GeometryCollection>();
    coll->addGeometry(std::make_shared<geom::Point>(1, 1));
    coll->addGeometry(std::make_shared<geom::LineString>(QVector<Coordinate>{Coordinate(0, 0), Coordinate(2, 0)}));
    QCOMPARE(coll->type(), GeometryType::GeometryCollection);
    QVERIFY(coll->extent().contains(1, 1));

    auto clone = circle.clone();
    QCOMPARE(clone->type(), GeometryType::Circle);
}

void TestOlGeomAndWkt::intersectsExtentAndClosestPoint()
{
    geom::Point p(5, 5);
    QVERIFY(p.intersectsExtent(Extent(0, 0, 10, 10)));
    QVERIFY(!p.intersectsExtent(Extent(6, 6, 7, 7)));
    QVERIFY(p.closestPoint(Coordinate(0, 0)).approximatelyEqual(Coordinate(5, 5)));

    geom::LineString line({Coordinate(0, 0), Coordinate(10, 0)});
    QVERIFY(line.intersectsExtent(Extent(4, -1, 6, 1)));
    QVERIFY(!line.intersectsExtent(Extent(4, 2, 6, 3)));
    const Coordinate cp = line.closestPoint(Coordinate(3, 4));
    QVERIFY(std::abs(cp.x - 3.0) < 1e-9);
    QVERIFY(std::abs(cp.y - 0.0) < 1e-9);

    QVector<Coordinate> ring = {Coordinate(0, 0), Coordinate(4, 0), Coordinate(4, 4), Coordinate(0, 4), Coordinate(0, 0)};
    QVector<Coordinate> hole = {Coordinate(1, 1), Coordinate(3, 1), Coordinate(3, 3), Coordinate(1, 3), Coordinate(1, 1)};
    geom::Polygon poly({ring, hole});
    QVERIFY(poly.contains(Coordinate(0.5, 0.5)));
    QVERIFY(!poly.contains(Coordinate(2, 2)));
    QVERIFY(poly.intersectsExtent(Extent(-1, -1, 1, 1)));
    QVERIFY(!poly.contains(Coordinate(2, 2)));
    const Coordinate insideClosest = poly.closestPoint(Coordinate(0.5, 0.5));
    QVERIFY(insideClosest.approximatelyEqual(Coordinate(0.5, 0.5)));
    const Coordinate holeClosest = poly.closestPoint(Coordinate(2, 2));
    QVERIFY(holeClosest.x >= 1.0 - 1e-9 && holeClosest.x <= 3.0 + 1e-9);
}

void TestOlGeomAndWkt::geoJsonMultiAndCollectionRoundTrip()
{
    const char* json = R"({
      "type":"FeatureCollection",
      "features":[
        {"type":"Feature","id":"mp","properties":{},
         "geometry":{"type":"MultiPoint","coordinates":[[0,0],[1,1]]}},
        {"type":"Feature","id":"ml","properties":{},
         "geometry":{"type":"MultiLineString","coordinates":[[[0,0],[1,0]],[[2,2],[3,3]]]}},
        {"type":"Feature","id":"mg","properties":{},
         "geometry":{"type":"MultiPolygon","coordinates":[[[[0,0],[2,0],[2,2],[0,2],[0,0]]]]}},
        {"type":"Feature","id":"gc","properties":{},
         "geometry":{"type":"GeometryCollection","geometries":[
            {"type":"Point","coordinates":[4,5]},
            {"type":"LineString","coordinates":[[0,0],[1,1]]}
         ]}}
      ]
    })";
    format::GeoJsonFormat fmt;
    format::GeoJsonReadOptions opt;
    opt.dataProjection = QStringLiteral("EPSG:4326");
    opt.featureProjection.clear();
    const auto features = fmt.readFeatures(QByteArray(json), opt);
    QCOMPARE(features.size(), 4);
    QCOMPARE(features[0]->geometry()->type(), GeometryType::MultiPoint);
    QCOMPARE(features[1]->geometry()->type(), GeometryType::MultiLineString);
    QCOMPARE(features[2]->geometry()->type(), GeometryType::MultiPolygon);
    QCOMPARE(features[3]->geometry()->type(), GeometryType::GeometryCollection);

    const QByteArray out = fmt.writeFeatures(features, opt);
    const auto back = fmt.readFeatures(out, opt);
    QCOMPARE(back.size(), 4);
    QCOMPARE(back[0]->geometry()->type(), GeometryType::MultiPoint);
    QCOMPARE(back[3]->geometry()->type(), GeometryType::GeometryCollection);
    const auto* gc = static_cast<geom::GeometryCollection*>(back[3]->geometry().get());
    QCOMPARE(gc->geometries().size(), 2);
}

void TestOlGeomAndWkt::wktRoundTripAllTypes()
{
    format::WktFormat wkt;
    format::WktReadOptions opt;
    opt.featureProjection.clear();

    const QStringList samples = {
        QStringLiteral("POINT (1 2)"),
        QStringLiteral("LINESTRING (0 0, 1 1, 2 0)"),
        QStringLiteral("POLYGON ((0 0, 4 0, 4 3, 0 3, 0 0), (1 1, 2 1, 2 2, 1 2, 1 1))"),
        QStringLiteral("MULTIPOINT ((0 0), (1 1))"),
        QStringLiteral("MULTIPOINT (0 0, 1 1)"),
        QStringLiteral("MULTILINESTRING ((0 0, 1 1), (2 2, 3 3))"),
        QStringLiteral("MULTIPOLYGON (((0 0, 1 0, 1 1, 0 1, 0 0)), ((2 2, 3 2, 3 3, 2 3, 2 2)))"),
        QStringLiteral("GEOMETRYCOLLECTION (POINT (1 2), LINESTRING (0 0, 1 1))")
    };
    const QVector<GeometryType> types = {
        GeometryType::Point, GeometryType::LineString, GeometryType::Polygon,
        GeometryType::MultiPoint, GeometryType::MultiPoint, GeometryType::MultiLineString,
        GeometryType::MultiPolygon, GeometryType::GeometryCollection
    };
    for (int i = 0; i < samples.size(); ++i) {
        auto g = wkt.readGeometry(samples[i], opt);
        QVERIFY2(g, qPrintable(samples[i]));
        QCOMPARE(g->type(), types[i]);
        const QString written = wkt.writeGeometry(*g);
        auto g2 = wkt.readGeometry(written, opt);
        QVERIFY2(g2, qPrintable(written));
        QCOMPARE(g2->type(), g->type());
    }
}

void TestOlGeomAndWkt::wktInvalidAndZAndProjection()
{
    format::WktFormat wkt;
    QVERIFY(wkt.readGeometry(QString()) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("POINT")) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("POINT (1)")) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("NOTAGEOM (1 2)")) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("POINT (1 2) extra")) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("POLYGON ((0 0, 1 1))")) != nullptr); // parsed even if degenerate ring

    auto z = wkt.readGeometry(QStringLiteral("POINT Z (1 2 3)"));
    QVERIFY(z);
    QCOMPARE(z->type(), GeometryType::Point);
    QVERIFY(static_cast<geom::Point*>(z.get())->coordinate().hasZ);
    QCOMPARE(static_cast<geom::Point*>(z.get())->coordinate().z, 3.0);

    format::WktReadOptions opt;
    opt.dataProjection = QStringLiteral("EPSG:4326");
    opt.featureProjection = QStringLiteral("EPSG:3857");
    auto p = wkt.readGeometry(QStringLiteral("POINT (116.4 39.9)"), opt);
    QVERIFY(p);
    const auto* pt = static_cast<geom::Point*>(p.get());
    const Coordinate expected = proj::fromLonLat(116.4, 39.9);
    QVERIFY(std::abs(pt->coordinate().x - expected.x) < 1e-3);
    QVERIFY(std::abs(pt->coordinate().y - expected.y) < 1e-3);

    format::WktWriteOptions wopt;
    wopt.dataProjection = QStringLiteral("EPSG:4326");
    wopt.featureProjection = QStringLiteral("EPSG:3857");
    const QString back = wkt.writeGeometry(*p, wopt);
    auto ll = wkt.readGeometry(back);
    QVERIFY(ll);
    QVERIFY(std::abs(static_cast<geom::Point*>(ll.get())->coordinate().x - 116.4) < 1e-6);
}

void TestOlGeomAndWkt::wktCoordinateSeparatorAndDimension()
{
    format::WktFormat wkt;
    QVERIFY(wkt.readGeometry(QStringLiteral("POINT (1-2)")) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("POINT Z (1 2)")) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("POINT (1 2 3)")) == nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("POINT Z (1 2 3)")) != nullptr);
    QVERIFY(wkt.readGeometry(QStringLiteral("LINESTRING (0 0, 1-1)")) == nullptr);
}

void TestOlGeomAndWkt::wktEmptyRoundTrip()
{
    format::WktFormat wkt;
    format::WktReadOptions opt;
    opt.featureProjection.clear();
    const QStringList empties = {
        QStringLiteral("POINT EMPTY"),
        QStringLiteral("LINESTRING EMPTY"),
        QStringLiteral("POLYGON EMPTY"),
        QStringLiteral("MULTIPOINT EMPTY"),
        QStringLiteral("MULTILINESTRING EMPTY"),
        QStringLiteral("MULTIPOLYGON EMPTY"),
        QStringLiteral("GEOMETRYCOLLECTION EMPTY")
    };
    for (const QString& sample : empties) {
        auto g = wkt.readGeometry(sample, opt);
        QVERIFY2(g, qPrintable(sample));
        QVERIFY(g->isEmpty());
        const QString written = wkt.writeGeometry(*g);
        QVERIFY2(written.contains(QStringLiteral("EMPTY")), qPrintable(written));
        QVERIFY(!written.contains(QStringLiteral("(0")));
        auto back = wkt.readGeometry(written, opt);
        QVERIFY2(back, qPrintable(written));
        QVERIFY(back->isEmpty());
        QCOMPARE(back->type(), g->type());
    }

    auto emptyPoint = wkt.readGeometry(QStringLiteral("POINT EMPTY"), opt);
    QVERIFY(emptyPoint);
    QVERIFY(static_cast<geom::Point*>(emptyPoint.get())->isEmpty());
}

void TestOlGeomAndWkt::wktDeepNestingRejected()
{
    format::WktFormat wkt;
    QString nested = QStringLiteral("POINT (1 2)");
    for (int i = 0; i < 40; ++i) {
        nested = QStringLiteral("GEOMETRYCOLLECTION (") + nested + QLatin1Char(')');
    }
    QVERIFY(wkt.readGeometry(nested) == nullptr);

    QString ok = QStringLiteral("POINT (1 2)");
    for (int i = 0; i < 8; ++i) {
        ok = QStringLiteral("GEOMETRYCOLLECTION (") + ok + QLatin1Char(')');
    }
    QVERIFY(wkt.readGeometry(ok) != nullptr);
}

void TestOlGeomAndWkt::emptyClosestPointAndNoFalseHit()
{
    const Coordinate query(12.0, 34.0);
    geom::Point emptyPt = geom::Point::empty();
    QVERIFY(!emptyPt.closestPoint(query).isValid());

    geom::LineString emptyLine;
    QVERIFY(!emptyLine.closestPoint(query).isValid());

    geom::Polygon emptyPoly;
    QVERIFY(!emptyPoly.closestPoint(query).isValid());

    geom::MultiPoint emptyMp;
    QVERIFY(!emptyMp.closestPoint(query).isValid());

    geom::MultiLineString emptyMl;
    QVERIFY(!emptyMl.closestPoint(query).isValid());

    geom::MultiPolygon emptyMpg;
    QVERIFY(!emptyMpg.closestPoint(query).isValid());

    geom::GeometryCollection emptyGc;
    QVERIFY(!emptyGc.closestPoint(query).isValid());

    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0, 0));
    map.view()->setResolution(1.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("empty"), std::make_shared<geom::Point>(geom::Point::empty())));
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("empty-line"), std::make_shared<geom::LineString>()));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    map.addLayer(layer);

    const QPointF any = map.getPixelFromCoordinate(Coordinate(0, 0));
    QVERIFY(map.getFeaturesAtPixel(any, 50.0).isEmpty());
    QVERIFY(src.getClosestFeatureToCoordinate(query) == nullptr);
}

void TestOlGeomAndWkt::wktExactCoordinateHoleDimensionRoundTrip()
{
    format::WktFormat wkt;
    format::WktReadOptions opt;
    opt.featureProjection.clear();

    auto poly = wkt.readGeometry(
        QStringLiteral("POLYGON ((0 0, 4 0, 4 3, 0 3, 0 0), (1 1, 2 1, 2 2, 1 2, 1 1))"), opt);
    QVERIFY(poly);
    const auto* p = static_cast<geom::Polygon*>(poly.get());
    QCOMPARE(p->rings().size(), 2);
    QVERIFY(p->rings().at(0).at(1).approximatelyEqual(Coordinate(4, 0)));
    QVERIFY(p->rings().at(1).at(0).approximatelyEqual(Coordinate(1, 1)));
    const QString written = wkt.writeGeometry(*poly);
    auto back = wkt.readGeometry(written, opt);
    QVERIFY(back);
    const auto* p2 = static_cast<geom::Polygon*>(back.get());
    QCOMPARE(p2->rings().size(), 2);
    QCOMPARE(p2->rings().at(0).size(), p->rings().at(0).size());
    for (int i = 0; i < p->rings().at(0).size(); ++i) {
        QVERIFY(p2->rings().at(0).at(i).approximatelyEqual(p->rings().at(0).at(i), 1e-12));
    }
    for (int i = 0; i < p->rings().at(1).size(); ++i) {
        QVERIFY(p2->rings().at(1).at(i).approximatelyEqual(p->rings().at(1).at(i), 1e-12));
    }

    auto z = wkt.readGeometry(QStringLiteral("POINT Z (1.5 2.5 3.5)"), opt);
    QVERIFY(z);
    const auto* zp = static_cast<geom::Point*>(z.get());
    QVERIFY(zp->coordinate().hasZ);
    QCOMPARE(zp->coordinate().x, 1.5);
    QCOMPARE(zp->coordinate().y, 2.5);
    QCOMPARE(zp->coordinate().z, 3.5);
    auto z2 = wkt.readGeometry(wkt.writeGeometry(*z), opt);
    QVERIFY(z2);
    QVERIFY(static_cast<geom::Point*>(z2.get())->coordinate().approximatelyEqual(
        Coordinate(1.5, 2.5, 3.5), 1e-12));
}

QTEST_MAIN(TestOlGeomAndWkt)
#include "test_ol_geom_and_wkt.moc"
