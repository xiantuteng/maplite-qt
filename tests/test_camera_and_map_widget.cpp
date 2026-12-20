#include "maplite/core/Projection.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/render/MapCamera.h"

#include <QtTest>
#include <QSignalSpy>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;
using namespace maplite::render;

class TestCameraAndMapWidget : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void cameraScreenGroundRoundTrip2D();
    void cameraRteHighZoom();
    void mapWidgetPropertiesAndSlots();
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

    QVERIFY(w.inertiaEnabled());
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

QTEST_MAIN(TestCameraAndMapWidget)
#include "test_camera_and_map_widget.moc"
