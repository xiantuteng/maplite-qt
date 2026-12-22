/**
 * End-to-end functional verification program.
 * Loads demo assets and exercises MapWidget APIs without requiring a display
 * (QT_QPA_PLATFORM=offscreen). Companion to the interactive demo GUI.
 */
#include "maplite/core/Projection.h"
#include "maplite/core/TileGrid.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/reproj/TileReprojector.h"
#include "maplite/source/MBTilesTileSource.h"
#include "maplite/source/OfflineDirectoryTileSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QFileInfo>
#include <QSignalSpy>
#include <QtTest>
#include <algorithm>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestFunctionalVerification : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void verifyAssetsPresent();
    void verifyOfflineTilesAndMbtiles();
    void verifyMapWidgetDemoWorkflow();
    void verifyBrowsingCachesStayBounded();
    void verifyReprojectionSwitch();
    void verifyGlobalWorldWrapsHorizontally();
    void verifyTerrainVectorOverlay();
};

void TestFunctionalVerification::initTestCase()
{
    registerMetaTypes();
    configureHighDpi();
}

void TestFunctionalVerification::verifyAssetsPresent()
{
    const QString root = QStringLiteral(MLQT_ASSETS_DIR);
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/terrain/demo_mountain.asc")));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/models/landmark_tower.obj")));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/models/modern_building.obj")));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/models/survey_drone.obj")));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/vector/demo_features.geojson")));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/tiles/0/0/0.png")));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/tiles/demo_raster.mbtiles")));
    QVERIFY(QFileInfo::exists(root + QStringLiteral("/tiles/demo_vector.mbtiles")));
}

void TestFunctionalVerification::verifyOfflineTilesAndMbtiles()
{
    source::OfflineDirectoryTileSource dir;
    QVERIFY(dir.open(QStringLiteral(MLQT_ASSETS_DIR "/tiles")));
    const QImage img = dir.getTile(TileCoord{0, 0, 0});
    QVERIFY(!img.isNull());
    QCOMPARE(img.width(), 256);

    source::MBTilesTileSource mb;
    QVERIFY(mb.open(QStringLiteral(MLQT_ASSETS_DIR "/tiles/demo_raster.mbtiles")));
    const QImage mbImg = mb.getRasterTile(TileCoord{0, 0, 0});
    QVERIFY(!mbImg.isNull());
}

void TestFunctionalVerification::verifyMapWidgetDemoWorkflow()
{
    MapWidget w;
    w.resize(800, 600);
    w.setBaseMapPreset(static_cast<int>(source::BaseMapPreset::OfflineGrid));
    w.flyTo(116.3974, 39.9093, 11.0, 45.0);
    w.setViewMode(ViewMode::Mode3D);
    QCOMPARE(w.viewMode(), ViewMode::Mode3D);

    QVERIFY(w.loadGeoJsonFile(QStringLiteral(MLQT_ASSETS_DIR "/vector/demo_features.geojson")));
    QVERIFY(w.demoVectorSource()->count() >= 3);

    QVERIFY(w.loadTerrainFile(QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc")));
    QVERIFY(w.map()->terrainLayer() != nullptr);

    QVERIFY(w.loadModelFile(QStringLiteral(MLQT_ASSETS_DIR "/models/landmark_tower.obj"),
                            116.3974, 39.9093));
    QVERIFY(w.map()->model3DLayer() != nullptr);
    QVERIFY(w.map()->model3DLayer()->instances().size() >= 1);

    w.fitExtent(116.38, 39.90, 116.42, 39.92);
    QVERIFY(w.zoom() > 0.0);

    QSignalSpy modeSpy(&w, &MapWidget::modeChanged);
    w.toggleViewMode();
    QCOMPARE(w.viewMode(), ViewMode::Mode2D);
    QVERIFY(modeSpy.count() >= 1);

    w.show();
    QTest::qWait(50);
    w.hide();
}

void TestFunctionalVerification::verifyBrowsingCachesStayBounded()
{
    MapWidget w;
    w.resize(480, 360);
    w.setBaseMapPreset(static_cast<int>(source::BaseMapPreset::OfflineGrid));
    w.renderer()->setTileTextureCacheCapacity(48);
    w.renderer()->setGlobeMeshCacheCapacity(128);
    w.renderer()->setTerrainMeshCacheCapacity(32);
    w.flyTo(116.4, 39.9, 10.0);
    w.show();
    QTest::qWait(50);
    if (!w.renderer()->isReady()) {
        QSKIP("OpenGL context unavailable in this environment");
    }

    for (int i = 0; i < 40; ++i) {
        w.setCenterLon(116.4 + (i % 8) * 0.02);
        w.setCenterLat(39.9 + (i / 8) * 0.02);
        w.setZoom(10.0 + (i % 3));
        QTest::qWait(5);
    }
    w.repaint();
    QTest::qWait(20);
    QVERIFY(w.renderer()->cachedTileTextureCount() <= 48);

    w.setViewMode(ViewMode::Mode3D);
    for (int i = 0; i < 12; ++i) {
        w.setCenterLon(116.4 + i * 0.05);
        w.setZoom(8.0 + (i % 3));
        QTest::qWait(5);
    }
    w.repaint();
    QTest::qWait(20);
    QVERIFY(w.renderer()->cachedGlobeMeshCount() <= 160);
    w.hide();
}

void TestFunctionalVerification::verifyReprojectionSwitch()
{
    MapWidget w;
    w.flyTo(116.4, 39.9, 8.0);
    w.setProjectionCode(QStringLiteral("EPSG:4326"));
    QCOMPARE(w.map()->view()->projectionCode(), QStringLiteral("EPSG:4326"));
    w.setProjectionCode(QStringLiteral("EPSG:3857"));
    QCOMPARE(w.map()->view()->projectionCode(), QStringLiteral("EPSG:3857"));

    reproj::TileReprojector engine;
    reproj::ReprojectRequest req;
    req.srcProjection = QStringLiteral("EPSG:3857");
    req.dstProjection = QStringLiteral("EPSG:4326");
    req.srcGrid = TileGrid::createForProjection(req.srcProjection);
    req.dstGrid = TileGrid::createForProjection(req.dstProjection);
    req.dstCoord = TileCoord{2, 1, 1};
    const QImage src(256, 256, QImage::Format_ARGB32);
    const QImage out = engine.reproject(req, [&](const TileCoord&) { return src; });
    QCOMPARE(out.width(), 256);
}

void TestFunctionalVerification::verifyGlobalWorldWrapsHorizontally()
{
    MapWidget w;
    w.resize(800, 300);
    w.setBaseMapPreset(static_cast<int>(source::BaseMapPreset::OfflineGrid));
    w.setViewMode(ViewMode::Mode2D);
    w.setPitchDeg(0.0);
    w.setCenterLon(0.0);
    w.setCenterLat(0.0);
    w.setZoom(0.0); // 世界宽度为 256 逻辑像素，横向可容纳多个世界副本
    w.renderer()->setTileFadeDurationMs(0);
    w.show();
    QTest::qWait(80);
    if (!w.renderer()->isReady()) {
        QSKIP("OpenGL context unavailable in this environment");
    }
    w.repaint();
    QTest::qWait(20);
    const QImage fb = w.grabFramebuffer();
    QVERIFY(!fb.isNull());
    const double dpr = static_cast<double>(fb.width()) / 800.0;
    const auto sample = [&](int logicalX, int logicalY) {
        const int x = std::clamp(static_cast<int>(std::lround(logicalX * dpr)), 0, fb.width() - 1);
        const int y = std::clamp(static_cast<int>(std::lround(logicalY * dpr)), 0, fb.height() - 1);
        return fb.pixelColor(x, y);
    };
    // 世界中心位于屏幕 (400,150)，世界宽度 256px => 相邻副本中心偏移 256px。
    const int y = 190;
    const QColor centerPx = sample(400 + 40, y);
    const QColor leftPx = sample(400 + 40 - 256, y);
    const QColor rightPx = sample(400 + 40 + 256, y);
    QVERIFY2(leftPx.red() < 200 && leftPx.blue() < 230,
             qPrintable(QStringLiteral("left copy missing, color %1").arg(leftPx.name())));
    QVERIFY2(rightPx.red() < 200 && rightPx.blue() < 230,
             qPrintable(QStringLiteral("right copy missing, color %1").arg(rightPx.name())));
    QVERIFY(std::abs(centerPx.red() - leftPx.red()) <= 8);
    QVERIFY(std::abs(centerPx.green() - leftPx.green()) <= 8);
    QVERIFY(std::abs(centerPx.blue() - leftPx.blue()) <= 8);
    QVERIFY(std::abs(centerPx.red() - rightPx.red()) <= 8);
    QVERIFY(std::abs(centerPx.green() - rightPx.green()) <= 8);
    QVERIFY(std::abs(centerPx.blue() - rightPx.blue()) <= 8);
    w.hide();
}

void TestFunctionalVerification::verifyTerrainVectorOverlay()
{
    MapWidget w;
    w.resize(800, 600);
    w.setBaseMapPreset(static_cast<int>(source::BaseMapPreset::OfflineGrid));
    QVERIFY(w.loadGeoJsonFile(QStringLiteral(MLQT_ASSETS_DIR "/vector/demo_features.geojson")));
    QVERIFY(w.loadTerrainFile(QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc")));
    w.setVerticalExaggeration(5.0);
    w.flyTo(116.4, 39.91, 12.0, 55.0);
    w.setPitchDeg(55.0);
    w.show();
    QTest::qWait(150);
    if (!w.renderer()->isReady()) {
        QSKIP("OpenGL context unavailable in this environment");
    }
    w.repaint();
    QTest::qWait(50);
    QVERIFY(w.renderer()->vectorsDrawnToTerrain());
    QVERIFY(w.renderer()->cachedVectorOverlayTextureCount() > 0);
    w.hide();
}

QTEST_MAIN(TestFunctionalVerification)
#include "test_functional_verification.moc"
