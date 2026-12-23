#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/render/MapCamera.h"

#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace maplite;

class TestOlViewAnimationPadding : public QObject {
    Q_OBJECT
private slots:
    void animateToInterpolatesAndFinishes();
    void animationCancelAndInterrupt();
    void animationSequenceRunsSegments();
    void paddingAffectsExtentFitAndPixelMapping();
    void moveLifecycleEvents();
};

void TestOlViewAnimationPadding::animateToInterpolatesAndFinishes()
{
    View view;
    view.setCenter(Coordinate(0.0, 0.0));
    view.setZoom(2.0);
    view.setRotation(0.0);
    view.setPitch(0.0);

    QSignalSpy started(&view, &View::animationStarted);
    QSignalSpy step(&view, &View::animationStep);
    QSignalSpy finished(&view, &View::animationFinished);
    QSignalSpy moveStart(&view, &View::moveStarted);
    QSignalSpy moveEnd(&view, &View::moveEnded);

    View::AnimationOptions opt;
    opt.center = Coordinate(100.0, 50.0);
    opt.zoom = 6.0;
    opt.rotationRad = 3.14159265358979323846 * 0.5;
    opt.pitchDeg = 30.0;
    opt.durationMs = 1000;
    view.animateTo(opt);
    QVERIFY(view.isAnimating());
    QCOMPARE(started.count(), 1);
    QCOMPARE(moveStart.count(), 1);

    view.stepAnimation(0);
    QVERIFY(std::abs(view.center().x) < 1e-9);
    QVERIFY(std::abs(view.zoom() - 2.0) < 1e-9);

    view.stepAnimation(500); // smoothstep(0.5) = 0.5
    QVERIFY(std::abs(view.center().x - 50.0) < 1e-6);
    QVERIFY(std::abs(view.center().y - 25.0) < 1e-6);
    QVERIFY(std::abs(view.zoom() - 4.0) < 1e-6);
    QVERIFY(std::abs(view.rotation() - 3.14159265358979323846 * 0.25) < 1e-6);
    QVERIFY(std::abs(view.pitch() - 15.0) < 1e-6);
    QVERIFY(std::abs(view.animationProgress() - 0.5) < 1e-6);
    QVERIFY(step.count() >= 1);

    view.stepAnimation(1000);
    QVERIFY(!view.isAnimating());
    QCOMPARE(finished.count(), 1);
    QVERIFY(std::abs(view.zoom() - 6.0) < 1e-9);
    QVERIFY(std::abs(view.pitch() - 30.0) < 1e-6);
    QVERIFY(std::abs(view.center().x - 100.0) < 1e-9);
    QVERIFY(std::abs(view.rotation() - 3.14159265358979323846 * 0.5) < 1e-6);
    // Finished should have ended the move immediately.
    QTRY_COMPARE(moveEnd.count(), 1);
    QVERIFY(!view.isMoving());

    // Custom linear easing + partial target leaves unspecified fields unchanged.
    view.setRotation(0.0);
    view.setPitch(10.0);
    View::AnimationOptions linear;
    linear.center = Coordinate(200.0, 50.0);
    linear.durationMs = 100;
    linear.easing = [](double t) { return t; };
    view.animateTo(linear);
    view.stepAnimation(50);
    QVERIFY(std::abs(view.center().x - 150.0) < 1e-6);
    QVERIFY(std::abs(view.zoom() - 6.0) < 1e-6);
    QVERIFY(std::abs(view.pitch() - 10.0) < 1e-6);
    view.cancelAnimation();
}

void TestOlViewAnimationPadding::animationCancelAndInterrupt()
{
    View view;
    view.setCenter(Coordinate(0.0, 0.0));
    view.setZoom(5.0);
    QSignalSpy canceled(&view, &View::animationCanceled);
    QSignalSpy finished(&view, &View::animationFinished);

    View::AnimationOptions opt;
    opt.center = Coordinate(1000.0, 0.0);
    opt.durationMs = 1000;
    opt.easing = [](double t) { return t; };
    view.animateTo(opt);
    view.stepAnimation(250);
    QVERIFY(std::abs(view.center().x - 250.0) < 1e-6);
    const double xAtCancel = view.center().x;
    view.cancelAnimation();
    QVERIFY(!view.isAnimating());
    QCOMPARE(canceled.count(), 1);
    QCOMPARE(finished.count(), 0);
    view.stepAnimation(1000);
    QVERIFY(std::abs(view.center().x - xAtCancel) < 1e-9);

    // A programmatic setter interrupts an active animation.
    view.animateTo(opt);
    view.stepAnimation(100);
    view.setCenter(Coordinate(7.0, 8.0));
    QVERIFY(!view.isAnimating());
    QCOMPARE(canceled.count(), 2);
    QVERIFY(std::abs(view.center().x - 7.0) < 1e-9);
    QVERIFY(std::abs(view.center().y - 8.0) < 1e-9);
}

void TestOlViewAnimationPadding::animationSequenceRunsSegments()
{
    View view;
    view.setCenter(Coordinate(0.0, 0.0));
    view.setZoom(2.0);
    QSignalSpy finished(&view, &View::animationFinished);
    QSignalSpy started(&view, &View::animationStarted);

    View::AnimationOptions a;
    a.center = Coordinate(100.0, 0.0);
    a.zoom = 4.0;
    a.durationMs = 100;
    a.easing = [](double t) { return t; };
    View::AnimationOptions b;
    b.center = Coordinate(100.0, 200.0);
    b.zoom = 6.0;
    b.durationMs = 200;
    b.easing = [](double t) { return t; };
    view.animateSequence({a, b});
    QCOMPARE(started.count(), 1);
    view.stepAnimation(0);
    view.stepAnimation(100);
    QVERIFY(std::abs(view.center().x - 100.0) < 1e-6);
    QVERIFY(std::abs(view.zoom() - 4.0) < 1e-6);
    QVERIFY(view.isAnimating());
    QCOMPARE(finished.count(), 0);
    // Second segment starts from segment A target.
    view.stepAnimation(100);
    QVERIFY(std::abs(view.center().x - 100.0) < 1e-6);
    QVERIFY(std::abs(view.center().y - 100.0) < 1e-6);
    QVERIFY(std::abs(view.zoom() - 5.0) < 1e-6);
    view.stepAnimation(200);
    QVERIFY(!view.isAnimating());
    QCOMPARE(finished.count(), 1);
    QVERIFY(std::abs(view.center().y - 200.0) < 1e-6);
    QVERIFY(std::abs(view.zoom() - 6.0) < 1e-6);
}

void TestOlViewAnimationPadding::paddingAffectsExtentFitAndPixelMapping()
{
    View view;
    view.setCenter(Coordinate(0.0, 0.0));
    view.setZoom(5.0);
    view.setRotation(0.0);
    view.setPadding(80.0, 0.0, 20.0, 120.0);
    QCOMPARE(view.paddingTop(), 80.0);
    QCOMPARE(view.paddingRight(), 0.0);
    QCOMPARE(view.paddingBottom(), 20.0);
    QCOMPARE(view.paddingLeft(), 120.0);
    QVERIFY(view.hasPadding());
    const QPointF cc = view.contentCenter(1000, 800);
    QCOMPARE(cc.x(), 560.0);
    QCOMPARE(cc.y(), 430.0);

    const double res = view.resolution();
    const Extent ext = view.calculateExtent(1000, 800);
    QVERIFY(std::abs(ext.width() - 880.0 * res) < 1e-6);
    QVERIFY(std::abs(ext.height() - 700.0 * res) < 1e-6);
    QVERIFY(std::abs(ext.center().x) < 1e-9);
    QVERIFY(std::abs(ext.center().y) < 1e-9);

    // fitExtent places given extent exactly inside padded content viewport.
    const Extent target(0.0, 0.0, 8800.0, 7000.0);
    view.fitExtent(target, 1000, 800);
    QVERIFY(std::abs(view.resolution() - 10.0) < 1e-6);
    QVERIFY(std::abs(view.center().x - 4400.0) < 1e-6);
    QVERIFY(std::abs(view.center().y - 3500.0) < 1e-6);
    const Extent visible = view.calculateExtent(1000, 800);
    QVERIFY(std::abs(visible.minX - target.minX) < 1e-4);
    QVERIFY(std::abs(visible.maxX - target.maxX) < 1e-4);
    QVERIFY(std::abs(visible.minY - target.minY) < 1e-4);
    QVERIFY(std::abs(visible.maxY - target.maxY) < 1e-4);

    // Map pixel conversions use the content center; camera matches.
    Map map;
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(5.0);
    map.view()->setPadding(80.0, 0.0, 20.0, 120.0);
    map.setViewportSize(1000, 800);
    const QPointF centerPx = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    QVERIFY(std::abs(centerPx.x() - 560.0) < 1e-6);
    QVERIFY(std::abs(centerPx.y() - 430.0) < 1e-6);
    QVERIFY(map.getCoordinateFromPixel(QPointF(560.0, 430.0)).approximatelyEqual(
        Coordinate(0.0, 0.0), 1e-6));

    render::MapCamera cam;
    cam.setViewportSize(QSize(1000, 800));
    cam.updateFromView(*map.view());
    bool ok = false;
    const Coordinate ground = cam.screenToGround(560.0, 430.0, 0.0, &ok);
    QVERIFY(ok);
    const double pxTol = map.view()->resolution() * 0.05;
    QVERIFY(std::abs(ground.x) < pxTol);
    QVERIFY(std::abs(ground.y) < pxTol);
    const Coordinate mapCoord = map.getCoordinateFromPixel(QPointF(700.0, 200.0));
    bool ok2 = false;
    const Coordinate camCoord = cam.screenToGround(700.0, 200.0, 0.0, &ok2);
    QVERIFY(ok2);
    QVERIFY(mapCoord.approximatelyEqual(camCoord, pxTol));

    view.clearPadding();
    QVERIFY(!view.hasPadding());
    QCOMPARE(view.contentCenter(1000, 800), QPointF(500.0, 400.0));
}

void TestOlViewAnimationPadding::moveLifecycleEvents()
{
    View view;
    QSignalSpy moveStart(&view, &View::moveStarted);
    QSignalSpy moveEnd(&view, &View::moveEnded);

    view.setCenter(Coordinate(10.0, 20.0));
    QCOMPARE(moveStart.count(), 1);
    QVERIFY(view.isMoving());
    QTRY_COMPARE_WITH_TIMEOUT(moveEnd.count(), 1, 500);
    QVERIFY(!view.isMoving());

    view.setZoom(7.0);
    view.setRotation(0.5);
    QCOMPARE(moveStart.count(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(moveEnd.count(), 2, 500);

    // Multiple changes coalesce into one moveEnded.
    view.setZoom(8.0);
    view.setZoom(9.0);
    view.setCenter(Coordinate(30.0, 40.0));
    QCOMPARE(moveStart.count(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(moveEnd.count(), 3, 500);
    QCOMPARE(moveStart.count(), 3);
}

QTEST_MAIN(TestOlViewAnimationPadding)
#include "test_ol_view_animation_padding.moc"
