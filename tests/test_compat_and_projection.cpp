#include "qtopenlayers/core/Coordinate.h"
#include "qtopenlayers/core/Extent.h"
#include "qtopenlayers/core/Projection.h"
#include "qtopenlayers/core/TileGrid.h"
#include "qtopenlayers/core/Types.h"
#include "qtopenlayers/qt/QtCompat.h"

#include <QtTest>
#include <QMetaType>
#include <cmath>

#if __has_include("qtopenlayers/QtOpenLayersConfig.h")
#  include "qtopenlayers/QtOpenLayersConfig.h"
#endif

using namespace ol;
using namespace ol::proj;

class TestCompatAndProjection : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();

    void wgs84WebMercatorRoundTrip_data();
    void wgs84WebMercatorRoundTrip();

    void mercatorLatClamp();
    void mercatorScaleFactor();

    void extentOperations();
    void tileGridWebMercator();
    void tileGridGeographic();

    void worldMercator3395RoundTrip();
    void utm50nRoundTrip();

    void registryTransformViaHub();
    void transformExtentSamples();

    void metaTypesRegistered();
    void qtCompatCompileSmoke();
    void configFlagsPresent();
};

void TestCompatAndProjection::initTestCase()
{
    registerMetaTypes();
    ProjectionRegistry::instance().ensureBuiltIns();
}

void TestCompatAndProjection::wgs84WebMercatorRoundTrip_data()
{
    QTest::addColumn<double>("lon");
    QTest::addColumn<double>("lat");

    QTest::newRow("equator_greenwich") << 0.0 << 0.0;
    QTest::newRow("beijing") << 116.3974 << 39.9093;
    QTest::newRow("new_york") << -74.0060 << 40.7128;
    QTest::newRow("sydney") << 151.2093 << -33.8688;
    QTest::newRow("near_pole_limit") << 10.0 << 85.0;
}

void TestCompatAndProjection::wgs84WebMercatorRoundTrip()
{
    QFETCH(double, lon);
    QFETCH(double, lat);

    const Coordinate merc = fromLonLat(lon, lat);
    QVERIFY(merc.isFinite());
    if (std::abs(lon) > 1e-12 || std::abs(lat) > 1e-12) {
        QVERIFY(std::abs(merc.x) + std::abs(merc.y) > 0.0);
    } else {
        QVERIFY(std::abs(merc.x) < 1e-9);
        QVERIFY(std::abs(merc.y) < 1e-9);
    }

    const Coordinate back = toLonLat(merc);
    QVERIFY(std::abs(back.x - lon) < 1e-8);
    QVERIFY(std::abs(back.y - lat) < 1e-8);

    // Round-trip distance in meters on mercator plane should be tiny.
    const Coordinate again = fromLonLat(back);
    QVERIFY(std::hypot(again.x - merc.x, again.y - merc.y) < 1e-5);
}

void TestCompatAndProjection::mercatorLatClamp()
{
    QCOMPARE(clampMercatorLat(90.0), kMaxMercatorLat);
    QCOMPARE(clampMercatorLat(-90.0), -kMaxMercatorLat);
    QCOMPARE(clampMercatorLat(45.0), 45.0);

    const Coordinate merc = fromLonLat(0.0, 90.0);
    const Coordinate back = toLonLat(merc);
    QVERIFY(std::abs(back.y - kMaxMercatorLat) < 1e-8);
}

void TestCompatAndProjection::mercatorScaleFactor()
{
    QVERIFY(std::abs(mercatorScaleAtLat(0.0) - 1.0) < 1e-12);
    QVERIFY(std::abs(mercatorScaleAtLat(60.0) - 0.5) < 1e-12);
    QVERIFY(std::abs(mercatorScaleAtLat(-60.0) - 0.5) < 1e-12);
}

void TestCompatAndProjection::extentOperations()
{
    Extent a(0, 0, 10, 10);
    Extent b(5, 5, 15, 15);
    QVERIFY(a.intersects(b));
    QVERIFY(a.contains(5, 5));
    QVERIFY(!a.contains(11, 5));

    const Extent i = a.intersection(b);
    QVERIFY(i.approximatelyEqual(Extent(5, 5, 10, 10)));

    Extent u = a;
    u.expand(b);
    QVERIFY(u.approximatelyEqual(Extent(0, 0, 15, 15)));

    const Coordinate c = a.center();
    QVERIFY(std::abs(c.x - 5.0) < 1e-12);
    QVERIFY(std::abs(c.y - 5.0) < 1e-12);

    QVERIFY(Extent::empty().isEmpty());
    QVERIFY(!Extent::world3857().isEmpty());
}

void TestCompatAndProjection::tileGridWebMercator()
{
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    QCOMPARE(grid.tileSize(), 256);
    QVERIFY(grid.maxZoom() >= 20);
    QVERIFY(std::abs(grid.resolution(0) - kInitialResolution3857) < 1e-6);

    const Coordinate beijing = fromLonLat(116.3974, 39.9093);
    const TileCoord z0 = grid.tileCoordForCoord(beijing.x, beijing.y, 0);
    QCOMPARE(z0.z, 0);
    QCOMPARE(z0.x, 0);
    QCOMPARE(z0.y, 0);

    const TileCoord z5 = grid.tileCoordForCoord(beijing.x, beijing.y, 5);
    const Extent te = grid.tileExtent(z5);
    QVERIFY(te.contains(beijing));

    int minX = 0, maxX = 0, minY = 0, maxY = 0;
    grid.tileRangeForExtent(te, 5, minX, maxX, minY, maxY);
    QVERIFY(minX <= z5.x && z5.x <= maxX);
    QVERIFY(minY <= z5.y && z5.y <= maxY);
}

void TestCompatAndProjection::tileGridGeographic()
{
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:4326"));
    // Zoom 0: world should cover two tiles in X.
    int minX = 0, maxX = 0, minY = 0, maxY = 0;
    grid.tileRangeForExtent(Extent::world4326(), 0, minX, maxX, minY, maxY);
    QCOMPARE(minX, 0);
    QCOMPARE(maxX, 1);
    QCOMPARE(minY, 0);
    QCOMPARE(maxY, 0);
}

void TestCompatAndProjection::worldMercator3395RoundTrip()
{
    const Coordinate lonLat(116.3974, 39.9093);
    const Coordinate xy = transform(lonLat, QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:3395"));
    QVERIFY(xy.isFinite());
    const Coordinate back = transform(xy, QStringLiteral("EPSG:3395"), QStringLiteral("EPSG:4326"));
    QVERIFY(std::abs(back.x - lonLat.x) < 1e-6);
    QVERIFY(std::abs(back.y - lonLat.y) < 1e-6);
}

void TestCompatAndProjection::utm50nRoundTrip()
{
    // Beijing is in UTM zone 50N.
    const QString utm = QStringLiteral("EPSG:32650");
    QVERIFY(ProjectionRegistry::instance().has(utm));

    const Coordinate lonLat(116.3974, 39.9093);
    const Coordinate en = transform(lonLat, QStringLiteral("EPSG:4326"), utm);
    QVERIFY(en.x > 100000.0 && en.x < 900000.0);
    QVERIFY(en.y > 0.0);

    const Coordinate back = transform(en, utm, QStringLiteral("EPSG:4326"));
    // UTM series should be accurate to ~1m / ~1e-5 deg for this case.
    QVERIFY(std::abs(back.x - lonLat.x) < 1e-5);
    QVERIFY(std::abs(back.y - lonLat.y) < 1e-5);

    int zone = 0;
    bool north = false;
    QVERIFY(parseUtmEpsg(utm, zone, north));
    QCOMPARE(zone, 50);
    QVERIFY(north);
}

void TestCompatAndProjection::registryTransformViaHub()
{
    // 3857 -> 3395 should go via 4326 hub.
    const Coordinate merc = fromLonLat(10.0, 50.0);
    const Coordinate m3395 = transform(merc, QStringLiteral("EPSG:3857"), QStringLiteral("EPSG:3395"));
    QVERIFY(m3395.isFinite());
    const Coordinate back = transform(m3395, QStringLiteral("EPSG:3395"), QStringLiteral("EPSG:3857"));
    QVERIFY(std::hypot(back.x - merc.x, back.y - merc.y) < 1.0); // < 1 meter
}

void TestCompatAndProjection::transformExtentSamples()
{
    const Extent lonLatBox(116.0, 39.5, 117.0, 40.5);
    const Extent mercBox = transformExtent(lonLatBox, QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:3857"));
    QVERIFY(!mercBox.isEmpty());
    QVERIFY(mercBox.contains(fromLonLat(116.5, 40.0)));
}

void TestCompatAndProjection::metaTypesRegistered()
{
    QVERIFY(QMetaType::type("ol::Coordinate") != QMetaType::UnknownType);
    QVERIFY(QMetaType::type("ol::Extent") != QMetaType::UnknownType);
    QVERIFY(QMetaType::type("ol::ViewMode") != QMetaType::UnknownType);
}

void TestCompatAndProjection::qtCompatCompileSmoke()
{
    // Ensure QtCompat helpers are usable on this Qt version.
    QImage img(4, 4, QImage::Format_RGBA8888);
    img.fill(Qt::red);
    const QImage flipped = ol::qt::flipVertical(img);
    QCOMPARE(flipped.width(), 4);
    QCOMPARE(flipped.height(), 4);
    ol::qt::configureHighDpi();
}

void TestCompatAndProjection::configFlagsPresent()
{
#if defined(QTOL_VERSION_MAJOR)
    QVERIFY(QTOL_VERSION_MAJOR >= 0);
#endif
#if defined(QTOL_HAVE_GDAL)
    QVERIFY(QTOL_HAVE_GDAL == 0 || QTOL_HAVE_GDAL == 1);
#endif
#if defined(QTOL_HAVE_ASSIMP)
    QVERIFY(QTOL_HAVE_ASSIMP == 0 || QTOL_HAVE_ASSIMP == 1);
#endif
#if defined(QTOL_HAVE_PROJ)
    QVERIFY(QTOL_HAVE_PROJ == 0 || QTOL_HAVE_PROJ == 1);
#endif
    QVERIFY(true);
}

QTEST_MAIN(TestCompatAndProjection)
#include "test_compat_and_projection.moc"
