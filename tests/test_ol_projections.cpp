#include "maplite/core/Projection.h"
#include "maplite/core/View.h"

#include <QtTest>
#include <cmath>

using namespace maplite;

class TestOlProjections : public QObject {
    Q_OBJECT
private slots:
    void builtInWorldProjections();
    void proj4RegistrationAndViewSwitch();
};

void TestOlProjections::builtInWorldProjections()
{
    auto& reg = proj::ProjectionRegistry::instance();
    reg.ensureBuiltIns();
    QVERIFY(reg.has(proj::equalEarthEpsgCode()));
    QVERIFY(reg.has(proj::mollweideCode()));
    QCOMPARE(proj::equalEarthEpsgCode(), QStringLiteral("EPSG:8857"));
    QCOMPARE(proj::mollweideCode(), QStringLiteral("ESRI:54009"));

    const QVector<Coordinate> samples = {
        Coordinate(0.0, 0.0), Coordinate(30.0, 45.0), Coordinate(-120.0, -60.0),
        Coordinate(180.0, 0.0), Coordinate(0.0, 89.0), Coordinate(-179.5, 20.0)};
    for (const Coordinate& c : samples) {
        for (const QString& code : {proj::equalEarthEpsgCode(), proj::mollweideCode()}) {
            const Coordinate xy = reg.transform(c, QStringLiteral("EPSG:4326"), code);
            QVERIFY(xy.isFinite());
            const Coordinate back = reg.transform(xy, code, QStringLiteral("EPSG:4326"));
            QVERIFY2(back.approximatelyEqual(c, 1e-6),
                     qPrintable(QStringLiteral("%1 (%2,%3) -> (%4,%5) -> (%6,%7)")
                                    .arg(code).arg(c.x).arg(c.y).arg(xy.x).arg(xy.y)
                                    .arg(back.x).arg(back.y)));
        }
    }
    const Coordinate origin = reg.transform(Coordinate(0, 0), QStringLiteral("EPSG:4326"),
                                             QStringLiteral("EPSG:8857"));
    QVERIFY(std::abs(origin.x) < 1e-9 && std::abs(origin.y) < 1e-9);
    const auto projInfo = reg.get(QStringLiteral("EPSG:8857"));
    QVERIFY(projInfo.isValid());
    QVERIFY(projInfo.tileGrid().resolutions().size() == 23);
}

void TestOlProjections::proj4RegistrationAndViewSwitch()
{
    QString error;
    QVERIFY(proj::registerProjectionFromProj4(QStringLiteral("CUSTOM:EE"),
                                             QStringLiteral("+proj=eqearth +R=6371000"),
                                             &error));
    QVERIFY(error.isEmpty());
    auto& reg = proj::ProjectionRegistry::instance();
    QVERIFY(reg.has(QStringLiteral("CUSTOM:EE")));
    const Coordinate c(20.0, 30.0);
    const Coordinate xy = reg.transform(c, QStringLiteral("EPSG:4326"), QStringLiteral("CUSTOM:EE"));
    QVERIFY(xy.isFinite());
    QVERIFY(reg.transform(xy, QStringLiteral("CUSTOM:EE"), QStringLiteral("EPSG:4326"))
                .approximatelyEqual(c, 1e-6));

    QVERIFY(!proj::registerProjectionFromProj4(QStringLiteral("CUSTOM:BAD"),
                                               QStringLiteral("+proj=unknown"), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!proj::registerProjectionFromProj4(QString(), QStringLiteral("+proj=moll"), &error));

    // View can switch to new projections preserving center location.
    View view;
    view.setCenter(proj::fromLonLat(116.4, 39.9));
    view.setZoom(4.0);
    view.setProjection(proj::equalEarthEpsgCode());
    QCOMPARE(view.projectionCode(), proj::equalEarthEpsgCode());
    QVERIFY(view.resolution() > 0.0);
    const Coordinate back = proj::transform(view.center(), view.projectionCode(),
                                            QStringLiteral("EPSG:4326"));
    QVERIFY(std::abs(back.x - 116.4) < 1e-6);
    QVERIFY(std::abs(back.y - 39.9) < 1e-6);
    view.setProjection(proj::mollweideCode());
    QCOMPARE(view.projectionCode(), proj::mollweideCode());
}

QTEST_MAIN(TestOlProjections)
#include "test_ol_projections.moc"
