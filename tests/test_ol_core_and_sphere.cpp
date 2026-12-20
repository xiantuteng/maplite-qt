#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/Sphere.h"
#include "maplite/core/View.h"
#include "maplite/qt/QtCompat.h"

#include <QtTest>
#include <cmath>

using namespace maplite;

class TestOlCoreAndSphere : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void haversineKnownDistances();
    void lengthAndAreaProjectionAware();
    void fromLonLatTransformExtent();
    void viewCalculateExtentAndZoomLimits();
    void viewConstrainExtentAndResolution();
    void antimeridianPolygonArea();
    void rotationAndExtremeZoomConstraints();
};

void TestOlCoreAndSphere::initTestCase()
{
    qt::registerMetaTypes();
    proj::ProjectionRegistry::instance().ensureBuiltIns();
}

void TestOlCoreAndSphere::haversineKnownDistances()
{
    QCOMPARE(sphere::getDistance(0, 0, 0, 0), 0.0);
    // One degree of latitude is ~111.2 km.
    const double dLat = sphere::getDistance(0.0, 0.0, 0.0, 1.0);
    QVERIFY(std::abs(dLat - 111195.0) < 500.0);

    // Beijing to Shanghai is roughly 1067 km.
    const double bjSh = sphere::getDistance(116.3974, 39.9093, 121.4737, 31.2304);
    QVERIFY(bjSh > 1000000.0 && bjSh < 1150000.0);
}

void TestOlCoreAndSphere::lengthAndAreaProjectionAware()
{
    QVector<Coordinate> line4326 = {Coordinate(0, 0), Coordinate(1, 0), Coordinate(1, 1)};
    const double len = sphere::getLength(line4326, QStringLiteral("EPSG:4326"));
    const double expected = sphere::getDistance(0, 0, 1, 0) + sphere::getDistance(1, 0, 1, 1);
    QVERIFY(std::abs(len - expected) < 1.0);

    QVector<Coordinate> merc;
    for (const Coordinate& c : line4326) {
        merc.push_back(proj::fromLonLat(c));
    }
    const double lenMerc = sphere::getLength(merc, QStringLiteral("EPSG:3857"));
    QVERIFY(std::abs(lenMerc - len) / len < 0.01);

    QVector<Coordinate> ring = {
        Coordinate(0, 0), Coordinate(1, 0), Coordinate(1, 1), Coordinate(0, 1), Coordinate(0, 0)
    };
    const double area = sphere::getArea({ring}, QStringLiteral("EPSG:4326"));
    // 1x1 degree near equator ~ 111.2km * 111.2km.
    QVERIFY(area > 1.2e10 && area < 1.3e10);

    QVector<Coordinate> hole = {
        Coordinate(0.25, 0.25), Coordinate(0.75, 0.25), Coordinate(0.75, 0.75),
        Coordinate(0.25, 0.75), Coordinate(0.25, 0.25)
    };
    const double withHole = sphere::getArea({ring, hole}, QStringLiteral("EPSG:4326"));
    QVERIFY(withHole < area);
    QVERIFY(withHole > 0.0);

    QCOMPARE(sphere::getLength({}, QStringLiteral("EPSG:4326")), 0.0);
    QCOMPARE(sphere::getArea({}, QStringLiteral("EPSG:4326")), 0.0);
}

void TestOlCoreAndSphere::fromLonLatTransformExtent()
{
    const Coordinate m = proj::fromLonLat(10.0, 20.0);
    const Coordinate back = proj::toLonLat(m);
    QVERIFY(std::abs(back.x - 10.0) < 1e-8);
    QVERIFY(std::abs(back.y - 20.0) < 1e-8);

    const Extent e4326(116.0, 39.5, 117.0, 40.5);
    const Extent e3857 = proj::transformExtent(e4326, QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:3857"));
    QVERIFY(e3857.isValid());
    QVERIFY(e3857.contains(proj::fromLonLat(116.5, 40.0)));
}

void TestOlCoreAndSphere::viewCalculateExtentAndZoomLimits()
{
    View view;
    view.setCenter(Coordinate(100.0, 200.0));
    view.setZoom(2.0);
    const Extent e = view.calculateExtent(100, 50);
    QVERIFY(e.isValid());
    QVERIFY(e.contains(view.center()));
    const double res = view.resolution();
    QVERIFY(std::abs(e.width() - 100.0 * res) < 1e-6);
    QVERIFY(std::abs(e.height() - 50.0 * res) < 1e-6);

    QVERIFY(view.calculateExtent(0, 10).isEmpty());

    view.setMinZoom(3.0);
    view.setMaxZoom(8.0);
    QCOMPARE(view.minZoom(), 3.0);
    QCOMPARE(view.maxZoom(), 8.0);
    view.setZoom(1.0);
    QCOMPARE(view.zoom(), 3.0);
    view.setZoom(20.0);
    QCOMPARE(view.zoom(), 8.0);

    // Defaults remain compatible with previous 0-22 clamp.
    View def;
    def.setZoom(-5.0);
    QCOMPARE(def.zoom(), View::kMinZoom);
    def.setZoom(99.0);
    QCOMPARE(def.zoom(), View::kMaxZoom);
}

void TestOlCoreAndSphere::viewConstrainExtentAndResolution()
{
    View view;
    view.setConstrainExtent(Extent(0, 0, 10, 10));
    QVERIFY(view.hasConstrainExtent());
    view.setCenter(Coordinate(-5, 20));
    QCOMPARE(view.center().x, 0.0);
    QCOMPARE(view.center().y, 10.0);
    view.clearConstrainExtent();
    QVERIFY(!view.hasConstrainExtent());
    view.setCenter(Coordinate(-5, 20));
    QCOMPARE(view.center().x, -5.0);

    view.setConstrainResolution(true);
    QVERIFY(view.constrainResolution());
    view.setZoom(4.4);
    QCOMPARE(view.zoom(), 4.0);
    view.setZoom(4.6);
    QCOMPARE(view.zoom(), 5.0);
    view.setConstrainResolution(false);
    view.setZoom(4.4);
    QVERIFY(std::abs(view.zoom() - 4.4) < 1e-12);
}

void TestOlCoreAndSphere::antimeridianPolygonArea()
{
    // 跨越 ±180° 的 2°×1° 盒子应走短边，面积接近赤道附近 2°×1°。
    QVector<Coordinate> wrapped = {
        Coordinate(179.0, 0.0), Coordinate(-179.0, 0.0), Coordinate(-179.0, 1.0),
        Coordinate(179.0, 1.0), Coordinate(179.0, 0.0)
    };
    QVector<Coordinate> local = {
        Coordinate(0.0, 0.0), Coordinate(2.0, 0.0), Coordinate(2.0, 1.0),
        Coordinate(0.0, 1.0), Coordinate(0.0, 0.0)
    };
    const double wrappedArea = sphere::getArea({wrapped}, QStringLiteral("EPSG:4326"));
    const double localArea = sphere::getArea({local}, QStringLiteral("EPSG:4326"));
    QVERIFY(wrappedArea > 2.0e10 && wrappedArea < 3.0e10);
    QVERIFY(std::abs(wrappedArea - localArea) / localArea < 0.02);
}

void TestOlCoreAndSphere::rotationAndExtremeZoomConstraints()
{
    View view;
    view.setRotation(3.0 * 3.14159265358979323846);
    QVERIFY(view.rotation() <= 3.14159265358979323846 + 1e-12);
    QVERIFY(view.rotation() >= -3.14159265358979323846 - 1e-12);
    view.setRotation(-5.0 * 3.14159265358979323846);
    QVERIFY(view.rotation() <= 3.14159265358979323846 + 1e-12);
    QVERIFY(view.rotation() >= -3.14159265358979323846 - 1e-12);

    view.setMinZoom(4.0);
    view.setMaxZoom(6.0);
    view.setZoom(-100.0);
    QCOMPARE(view.zoom(), 4.0);
    view.setZoom(100.0);
    QCOMPARE(view.zoom(), 6.0);

    view.setRotation(1.5707963267948966);
    const Extent e = view.calculateExtent(80, 40);
    QVERIFY(e.isValid());
    QVERIFY(e.width() > 0.0);
    QVERIFY(e.height() > 0.0);
}

QTEST_MAIN(TestOlCoreAndSphere)
#include "test_ol_core_and_sphere.moc"
