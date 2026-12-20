/**
 * End-to-end functional verification program.
 * Loads demo assets and exercises MapWidget APIs without requiring a display
 * (QT_QPA_PLATFORM=offscreen). Companion to the interactive demo GUI.
 */
#include "qtopenlayers/core/Projection.h"
#include "qtopenlayers/core/TileGrid.h"
#include "qtopenlayers/qt/MapWidget.h"
#include "qtopenlayers/qt/QtCompat.h"
#include "qtopenlayers/reproj/TileReprojector.h"
#include "qtopenlayers/source/MBTilesTileSource.h"
#include "qtopenlayers/source/OfflineDirectoryTileSource.h"
#include "qtopenlayers/source/XYZTileSource.h"

#include <QFileInfo>
#include <QSignalSpy>
#include <QtTest>

using namespace ol;
using namespace ol::qt;

class TestFunctionalVerification : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void verifyAssetsPresent();
    void verifyOfflineTilesAndMbtiles();
    void verifyMapWidgetDemoWorkflow();
    void verifyBrowsingCachesStayBounded();
    void verifyReprojectionSwitch();
};

void TestFunctionalVerification::initTestCase()
{
    registerMetaTypes();
    configureHighDpi();
}

void TestFunctionalVerification::verifyAssetsPresent()
{
    const QString root = QStringLiteral(QTOL_ASSETS_DIR);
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
    QVERIFY(dir.open(QStringLiteral(QTOL_ASSETS_DIR "/tiles")));
    const QImage img = dir.getTile(TileCoord{0, 0, 0});
    QVERIFY(!img.isNull());
    QCOMPARE(img.width(), 256);

    source::MBTilesTileSource mb;
    QVERIFY(mb.open(QStringLiteral(QTOL_ASSETS_DIR "/tiles/demo_raster.mbtiles")));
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

    QVERIFY(w.loadGeoJsonFile(QStringLiteral(QTOL_ASSETS_DIR "/vector/demo_features.geojson")));
    QVERIFY(w.demoVectorSource()->count() >= 3);

    QVERIFY(w.loadTerrainFile(QStringLiteral(QTOL_ASSETS_DIR "/terrain/demo_mountain.asc")));
    QVERIFY(w.map()->terrainLayer() != nullptr);

    QVERIFY(w.loadModelFile(QStringLiteral(QTOL_ASSETS_DIR "/models/landmark_tower.obj"),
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

QTEST_MAIN(TestFunctionalVerification)
#include "test_functional_verification.moc"
