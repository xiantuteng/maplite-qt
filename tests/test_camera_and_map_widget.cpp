#include "maplite/core/Projection.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/render/MapCamera.h"

#include <QtTest>
#include <QMatrix4x4>
#include <QSignalSpy>
#include <QVector3D>
#include <cmath>
#include <limits>

using namespace maplite;
using namespace maplite::qt;
using namespace maplite::render;

class TestCameraAndMapWidget : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void cameraScreenGroundRoundTrip2D();
    void cameraRteHighZoom();
    void cameraScreenToGroundNonZeroZAndHorizon();
    void mapPixelConversionMatchesCameraWhenRotated();
    void mapWidgetPropertiesAndSlots();
    void mapWidgetTilted2DDragKeepsCameraPlaneStable();
    void mapWidgetTilted2DDragAcrossHorizonDoesNotTeleport();
};

void TestCameraAndMapWidget::initTestCase()
{
    maplite::qt::registerMetaTypes();
    configureHighDpi();
}

void TestCameraAndMapWidget::cameraScreenGroundRoundTrip2D()
{
    View view;
    view.setMode(ViewMode::Mode2D);
    view.setCenter(proj::fromLonLat(116.4, 39.9));
    view.setZoom(10);

    MapCamera cam;
    cam.setViewportSize(QSize(800, 600));
    cam.updateFromView(view);

    const Coordinate ground = cam.screenToGround(400, 300);
    QVERIFY(std::hypot(ground.x - view.center().x, ground.y - view.center().y) < 5.0);
}

void TestCameraAndMapWidget::cameraRteHighZoom()
{
    View view;
    view.setCenter(proj::fromLonLat(116.3974, 39.9093));
    view.setZoom(18);
    MapCamera cam;
    cam.setViewportSize(QSize(1024, 768));
    cam.updateFromView(view);
    // Local matrices should be finite; distance positive.
    QVERIFY(cam.cameraDistance() > 0.0);
    const Ray ray = cam.screenToRay(512, 384);
    QVERIFY(std::isfinite(ray.origin.x()));
    QVERIFY(std::isfinite(ray.direction.z()));
}

void TestCameraAndMapWidget::cameraScreenToGroundNonZeroZAndHorizon()
{
    View view;
    view.setMode(ViewMode::Mode2D);
    view.setCenter(proj::fromLonLat(116.4, 39.9));
    view.setZoom(12);
    view.setPitch(0.0);

    MapCamera cam;
    cam.setViewportSize(QSize(800, 600));
    cam.updateFromView(view);

    bool ok = false;
    const Coordinate orthoHit = cam.screenToGround(400, 300, 0.0, &ok);
    QVERIFY(ok);
    QVERIFY(std::hypot(orthoHit.x - view.center().x, orthoHit.y - view.center().y) < 5.0);

    ok = false;
    const Coordinate orthoRaised = cam.screenToGround(400, 300, 120.0, &ok);
    QVERIFY(ok);
    QCOMPARE(orthoRaised.z, 120.0);

    view.setPitch(45.0);
    const double groundZ = 250.0;
    cam.updateFromView(view, groundZ);

    ok = false;
    const Coordinate hit = cam.screenToGround(400, 300, groundZ, &ok);
    QVERIFY(ok);
    QVERIFY(std::hypot(hit.x - view.center().x, hit.y - view.center().y) < 8.0);
    QCOMPARE(hit.z, groundZ);

    view.setPitch(75.0);
    cam.updateFromView(view, groundZ);
    ok = true;
    const Coordinate sky = cam.screenToGround(400, 0, groundZ, &ok);
    QVERIFY(!ok);
    QVERIFY(std::isfinite(sky.x));
    QVERIFY(std::isfinite(sky.y));
    QCOMPARE(sky.z, 0.0);
    QVERIFY(std::hypot(sky.x - view.center().x, sky.y - view.center().y) < 1.0);

    view.setMode(ViewMode::Mode3D);
    view.setPitch(50.0);
    cam.updateFromView(view, groundZ);
    ok = false;
    const Coordinate hit3d = cam.screenToGround(400, 300, groundZ, &ok);
    QVERIFY(ok);
    QCOMPARE(hit3d.z, groundZ);
    view.setPitch(75.0);
    cam.updateFromView(view, groundZ);
    ok = true;
    const Coordinate sky3d = cam.screenToGround(400, 0, groundZ, &ok);
    QVERIFY(!ok);
    QVERIFY(std::isfinite(sky3d.x));
    QVERIFY(std::isfinite(sky3d.y));
}

void TestCameraAndMapWidget::mapPixelConversionMatchesCameraWhenRotated()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setMode(ViewMode::Mode2D);
    map.view()->setCenter(Coordinate(1000.0, 2000.0));
    map.view()->setResolution(2.0);

    MapCamera cam;
    cam.setViewportSize(QSize(400, 300));

    const double rotations[] = {0.0, 0.5, -0.8, 1.2};
    const QPointF pixels[] = {QPointF(50, 40), QPointF(200, 150), QPointF(360, 260)};
    for (double rot : rotations) {
        map.view()->setRotation(rot);
        cam.updateFromView(*map.view(), 0.0);
        for (const QPointF& px : pixels) {
            bool ok = false;
            const Coordinate fromCamera = cam.screenToGround(px.x(), px.y(), 0.0, &ok);
            QVERIFY(ok);
            const Coordinate fromMap = map.getCoordinateFromPixel(px);
            QVERIFY2(std::hypot(fromMap.x - fromCamera.x, fromMap.y - fromCamera.y) < 1e-2,
                     "getCoordinateFromPixel 与相机投影不一致");
            const QPointF back = map.getPixelFromCoordinate(fromMap);
            QVERIFY(std::abs(back.x() - px.x()) < 1e-6);
            QVERIFY(std::abs(back.y() - px.y()) < 1e-6);
        }
    }
}

void TestCameraAndMapWidget::mapWidgetPropertiesAndSlots()
{
    MapWidget w;
    w.resize(640, 480);
    // Do not show(); property/slot logic should work without GL makeCurrent for most setters.
    w.setCenterLon(116.4);
    w.setCenterLat(39.9);
    w.setZoom(8);
    QCOMPARE(w.centerLon(), 116.4);
    QCOMPARE(w.centerLat(), 39.9);
    QCOMPARE(w.zoom(), 8.0);

    QSignalSpy modeSpy(&w, &MapWidget::modeChanged);
    w.setViewMode(ViewMode::Mode3D);
    QCOMPARE(w.viewMode(), ViewMode::Mode3D);
    QVERIFY(modeSpy.count() >= 1);

    w.zoomIn();
    QCOMPARE(w.zoom(), 9.0);
    w.zoomOut();
    QCOMPARE(w.zoom(), 8.0);

    w.flyTo(121.5, 31.2, 11.0, 50.0);
    QVERIFY(std::abs(w.centerLon() - 121.5) < 1e-6);
    QVERIFY(std::abs(w.centerLat() - 31.2) < 1e-6);
    QCOMPARE(w.zoom(), 11.0);

    QVERIFY(w.fpsDisplayEnabled());
    QCOMPARE(w.currentFps(), 0.0);
    QCOMPARE(w.currentFrameTimeMs(), 0.0);
    QVERIFY(w.fpsHistory().isEmpty());
    w.setFpsDisplayEnabled(false);
    QVERIFY(!w.fpsDisplayEnabled());
    w.setFpsDisplayEnabled(true);
    QVERIFY(w.fpsDisplayEnabled());

    QVERIFY(w.inertiaEnabled());
    w.setVerticalExaggeration(4.0);
    QCOMPARE(w.verticalExaggeration(), 4.0);
    w.setVerticalExaggeration(-2.0);
    QCOMPARE(w.verticalExaggeration(), 4.0);
    w.setVerticalExaggeration(std::numeric_limits<double>::quiet_NaN());
    QCOMPARE(w.verticalExaggeration(), 4.0);
    w.setVerticalExaggeration(std::numeric_limits<double>::infinity());
    QCOMPARE(w.verticalExaggeration(), 4.0);
    QSignalSpy flySpy(&w, &MapWidget::flyFinished);
    w.flyToAnimated(116.4, 39.9, 10.0, 45.0, 120);
    QVERIFY(w.isAnimating());
    QTRY_COMPARE_WITH_TIMEOUT(flySpy.count(), 1, 1500);
    QVERIFY(!w.isAnimating());
    QVERIFY(std::abs(w.centerLon() - 116.4) < 1e-4);
    QVERIFY(std::abs(w.centerLat() - 39.9) < 1e-4);
    QVERIFY(std::abs(w.zoom() - 10.0) < 1e-4);

    QVERIFY(w.loadTerrainFile(QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc")));
    QVERIFY(w.loadModelFile(QStringLiteral(MLQT_ASSETS_DIR "/models/landmark_tower.obj"), 116.4, 39.9));
}

void TestCameraAndMapWidget::mapWidgetTilted2DDragKeepsCameraPlaneStable()
{
    MapWidget w;
    w.resize(640, 480);
    w.setViewMode(ViewMode::Mode2D);
    QVERIFY(w.loadTerrainFile(QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc")));
    w.flyTo(116.5, 39.75, 16.0);
    w.setPitchDeg(45.0);
    w.setVerticalExaggeration(8.0);
    w.setInertiaEnabled(false);

    w.show();
    QTest::qWait(50);
    if (!w.renderer()->isReady()) {
        QSKIP("OpenGL context unavailable in this environment");
    }

    const auto cameraPlaneZ = [&w]() {
        bool ok = false;
        const QMatrix4x4 inv = w.camera()->viewMatrix().inverted(&ok);
        if (!ok) {
            return 0.0;
        }
        const QVector3D eye = inv.map(QVector3D(0.f, 0.f, 0.f));
        const double pitchRad = w.pitchDeg() * proj::kPi / 180.0;
        return static_cast<double>(eye.z()) - w.camera()->cameraDistance() * std::cos(pitchRad);
    };
    const auto settleCamera = [&w]() {
        for (int i = 0; i < 90; ++i) {
            w.repaint();
            QTest::qWait(16);
        }
        w.repaint();
    };

    settleCamera();
    const double plane0 = cameraPlaneZ();
    QVERIFY2(plane0 > 50.0, "tilted 2D terrain should raise camera clearance at high zoom");

    const double lon0 = w.centerLon();
    const double lat0 = w.centerLat();
    const QPoint start(320, 400);
    QTest::mousePress(&w, Qt::LeftButton, Qt::NoModifier, start);
    w.repaint();
    QVERIFY(std::abs(cameraPlaneZ() - plane0) < 1.0);

    QPoint last = start;
    for (int i = 1; i <= 20; ++i) {
        last = QPoint(320, 400 - i * 18);
        QTest::mouseMove(&w, last);
        w.repaint();
        QVERIFY2(std::abs(cameraPlaneZ() - plane0) < 1.0,
                 "camera ground plane jumped while dragging across terrain");
    }

    const double planeFrozen = cameraPlaneZ();
    QTest::mouseRelease(&w, Qt::LeftButton, Qt::NoModifier, last);
    w.repaint();
    const double planeAfterRelease = cameraPlaneZ();
    QVERIFY(std::hypot(w.centerLon() - lon0, w.centerLat() - lat0) > 1e-4);
    QVERIFY2(std::abs(planeAfterRelease - planeFrozen) < 80.0,
             "camera elevation snapped immediately after drag ended");

    settleCamera();
    const double planeSettled = cameraPlaneZ();
    if (std::abs(planeSettled - planeFrozen) > 12.0) {
        QVERIFY2(std::abs(planeAfterRelease - planeFrozen) + 1.0
                     < std::abs(planeSettled - planeFrozen),
                 "camera elevation did not ease smoothly after drag");
    }
    w.hide();
}

void TestCameraAndMapWidget::mapWidgetTilted2DDragAcrossHorizonDoesNotTeleport()
{
    MapWidget w;
    w.resize(640, 480);
    w.setViewMode(ViewMode::Mode2D);
    QVERIFY(w.loadTerrainFile(QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc")));
    w.flyTo(116.5, 39.75, 12.0);
    w.setPitchDeg(75.0);
    w.setVerticalExaggeration(5.0);
    w.setInertiaEnabled(true);

    w.show();
    QTest::qWait(50);
    if (!w.renderer()->isReady()) {
        QSKIP("OpenGL context unavailable in this environment");
    }
    w.repaint();

    QTest::mousePress(&w, Qt::LeftButton, Qt::NoModifier, QPoint(320, 320));
    bool crossedHorizon = false;
    Coordinate centerAtHorizon;
    for (int y = 310; y >= 0; y -= 10) {
        bool ok = false;
        w.camera()->screenToGround(320.0, static_cast<double>(y), 0.0, &ok);
        const Coordinate before = w.map()->view()->center();
        QTest::mouseMove(&w, QPoint(320, y));
        w.repaint();
        const Coordinate after = w.map()->view()->center();
        const double step = std::hypot(after.x - before.x, after.y - before.y);
        if (!ok) {
            if (!crossedHorizon) {
                crossedHorizon = true;
                centerAtHorizon = after;
            }
            QVERIFY2(step < 1.0, "invalid horizon ray still moved the map center");
        }
    }
    QVERIFY2(crossedHorizon, "drag path never reached sky/horizon rays");
    const Coordinate c1 = w.map()->view()->center();
    QVERIFY(std::hypot(c1.x - centerAtHorizon.x, c1.y - centerAtHorizon.y) < 1.0);

    QTest::mouseRelease(&w, Qt::LeftButton, Qt::NoModifier, QPoint(320, 0));
    QTest::qWait(120);
    const Coordinate c2 = w.map()->view()->center();
    const double coasted = std::hypot(c2.x - c1.x, c2.y - c1.y);
    QVERIFY2(coasted < 1.0, "horizon drag left residual inertia after invalid rays");
    QVERIFY(!w.isAnimating());
    w.hide();
}

QTEST_MAIN(TestCameraAndMapWidget)
#include "test_camera_and_map_widget.moc"
