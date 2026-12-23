#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/Sphere.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/source/VectorSource.h"

#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace maplite;

namespace {
QPointF pixelOf(const Map& map, double lon, double lat)
{
    return map.getPixelFromCoordinate(proj::fromLonLat(lon, lat));
}
} // namespace

class TestOlMeasure : public QObject {
    Q_OBJECT
private slots:
    void distanceMeasureGeodesicAndPlanar();
    void areaMeasureAndCancelKeys();
};

void TestOlMeasure::distanceMeasureGeodesicAndPlanar()
{
    Map map;
    map.setViewportSize(800, 600);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(1.0);
    map.view()->setRotation(0.0);

    auto measure = std::make_shared<MeasureInteraction>();
    measure->setMode(MeasureMode::Distance);
    measure->setGeodesic(true);
    auto target = std::make_shared<source::VectorSource>();
    measure->setTargetSource(target.get());
    map.addInteraction(measure);

    QSignalSpy started(measure.get(), &MeasureInteraction::measureStarted);
    QSignalSpy changed(measure.get(), &MeasureInteraction::measureChanged);
    QSignalSpy finished(measure.get(), &MeasureInteraction::measureFinished);
    QVERIFY(!measure->sketchStyle().circle.has_value() == false);

    const QPointF pA = pixelOf(map, 0.0, 0.0);
    const QPointF pB = pixelOf(map, 1.0, 0.0);
    const QPointF pC = pixelOf(map, 1.0, 1.0);

    QVERIFY(measure->handlePointerDown(pA, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->isMeasuring());
    QCOMPARE(started.count(), 1);
    QCOMPARE(finished.count(), 0);
    // One point alone has no result yet, sketch is a Point for handle drawing.
    QVERIFY(measure->sketch() && measure->sketch()->type() == GeometryType::Point);

    QVERIFY(measure->handlePointerMove(pB, Qt::NoModifier));
    QVERIFY(measure->hasResult());
    const Coordinate cA = map.getCoordinateFromPixel(pA);
    const Coordinate cB = map.getCoordinateFromPixel(pB);
    const double previewDist = sphere::getLength({cA, cB}, map.view()->projectionCode());
    QVERIFY(std::abs(measure->value() - previewDist) < 1e-3);
    QVERIFY(measure->sketch()->type() == GeometryType::LineString);

    QVERIFY(measure->handlePointerDown(pB, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handlePointerMove(pC, Qt::NoModifier));
    QVERIFY(measure->handlePointerDown(pC, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handlePointerMove(pC, Qt::NoModifier));
    // Finish (double-click or Enter).
    QVERIFY(measure->handleKey(Qt::Key_Return, Qt::NoModifier));
    QCOMPARE(finished.count(), 1);
    QVERIFY(!measure->isMeasuring());
    const QVector<Coordinate> pts = {cA, cB, map.getCoordinateFromPixel(pC)};
    const double expected = sphere::getLength(pts, map.view()->projectionCode());
    QVERIFY(std::abs(measure->value() - expected) < 1e-2);
    QCOMPARE(measure->unit(), QStringLiteral("m"));
    QVERIFY(measure->resultText().contains(QStringLiteral("距离")));
    QCOMPARE(target->count(), 1);
    QCOMPARE(target->features().first()->property(QStringLiteral("measure")).toString(),
             QStringLiteral("distance"));
    QVERIFY(std::abs(target->features().first()->property(QStringLiteral("value")).toDouble()
                     - expected) < 1e-2);
    QVERIFY(changed.count() > 0);

    // Planar mode.
    auto planar = std::make_shared<MeasureInteraction>();
    planar->setMode(MeasureMode::Distance);
    planar->setGeodesic(false);
    map.addInteraction(planar);
    QVERIFY(planar->handlePointerDown(pA, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(planar->handlePointerDown(pB, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(planar->handleDoubleClick(pB, Qt::LeftButton, Qt::NoModifier));
    const double planarExpected = map.getCoordinateFromPixel(pA).distance2D(
        map.getCoordinateFromPixel(pB));
    QVERIFY(std::abs(planar->value() - planarExpected) < 1e-6);
    QCOMPARE(planar->unit(), QStringLiteral("map-unit"));
}

void TestOlMeasure::areaMeasureAndCancelKeys()
{
    Map map;
    map.setViewportSize(800, 600);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);

    auto measure = std::make_shared<MeasureInteraction>();
    measure->setMode(MeasureMode::Area);
    measure->setGeodesic(true);
    auto target = std::make_shared<source::VectorSource>();
    measure->setTargetSource(target.get());
    map.addInteraction(measure);
    QSignalSpy aborted(measure.get(), &MeasureInteraction::measureAborted);
    QSignalSpy finished(measure.get(), &MeasureInteraction::measureFinished);

    const QPointF p0 = pixelOf(map, 0.0, 0.0);
    const QPointF p1 = pixelOf(map, 0.1, 0.0);
    const QPointF p2 = pixelOf(map, 0.1, 0.1);
    const QPointF p3 = pixelOf(map, 0.0, 0.1);

    QVERIFY(measure->handlePointerDown(p0, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handlePointerDown(p1, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handlePointerDown(p2, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handlePointerMove(p3, Qt::NoModifier));
    QVERIFY(measure->hasResult());
    QVERIFY(measure->sketch() && measure->sketch()->type() == GeometryType::Polygon);
    // Undo one point, then re-add p2.
    QVERIFY(measure->handleKey(Qt::Key_Backspace, Qt::NoModifier));
    QCOMPARE(measure->vertices().size(), 2);
    QVERIFY(measure->handlePointerDown(p2, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handlePointerDown(p3, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handleKey(Qt::Key_Enter, Qt::NoModifier));
    QCOMPARE(finished.count(), 1);
    QVERIFY(!measure->isMeasuring());
    QCOMPARE(measure->unit(), QStringLiteral("m2"));
    QVERIFY(measure->value() > 1e6); // ~0.01 deg² near equator > 100 km²
    QVERIFY(measure->resultText().contains(QStringLiteral("面积")));
    QCOMPARE(target->count(), 1);
    QCOMPARE(target->features().first()->geometry()->type(), GeometryType::Polygon);
    QCOMPARE(target->features().first()->property(QStringLiteral("measure")).toString(),
             QStringLiteral("area"));

    // Escape cancels an in-progress measurement without writing features.
    QVERIFY(measure->handlePointerDown(p0, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handlePointerDown(p1, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handleKey(Qt::Key_Escape, Qt::NoModifier));
    QCOMPARE(aborted.count(), 1);
    QVERIFY(!measure->isMeasuring());
    QCOMPARE(target->count(), 1);

    // Non-enough points finish resets without emitting finish.
    QVERIFY(measure->handlePointerDown(p0, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(measure->handleKey(Qt::Key_Return, Qt::NoModifier));
    QCOMPARE(finished.count(), 1);
    QVERIFY(!measure->isMeasuring());

    // Inactive interaction ignores pointer events.
    measure->setActive(false);
    QVERIFY(!measure->handlePointerDown(p0, Qt::LeftButton, Qt::NoModifier));
}

QTEST_MAIN(TestOlMeasure)
#include "test_ol_measure.moc"
