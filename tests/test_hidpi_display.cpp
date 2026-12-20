#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/render/MapRenderer.h"
#include "maplite/source/ProceduralTileGenerator.h"
#include "maplite/source/TileCoord.h"
#include "maplite/source/XYZTileSource.h"

#include <QtTest>
#include <QTemporaryDir>

using namespace maplite;
using namespace maplite::source;

class TestHiDpiDisplay : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void proceduralTileScalesWithPixelRatio();
    void xyzSourceRasterizesAtPixelRatio();
    void cartoRetinaUrlSeparatesCache();
    void rendererDisplaySetters();
    void mapWidgetDisplayScaleModes();
    void mapWidgetLabelsSyncWithBaseMap();
};

void TestHiDpiDisplay::initTestCase()
{
    maplite::qt::registerMetaTypes();
}

void TestHiDpiDisplay::proceduralTileScalesWithPixelRatio()
{
    const QImage normal = ProceduralTileGenerator::generate(TileCoord{1, 0, 0}, 256, 1.0);
    const QImage retina = ProceduralTileGenerator::generate(TileCoord{1, 0, 0}, 512, 2.0);
    QCOMPARE(normal.width(), 256);
    QCOMPARE(normal.height(), 256);
    QCOMPARE(retina.width(), 512);
    QCOMPARE(retina.height(), 512);
    QVERIFY(!retina.isNull());
    QVERIFY(retina.pixelColor(10, 10).alpha() > 0);
}

void TestHiDpiDisplay::xyzSourceRasterizesAtPixelRatio()
{
    XYZTileSource src;
    src.setPreset(BaseMapPreset::OfflineGrid);
    QCOMPARE(src.tilePixelSize(), 256);
    src.setPixelRatio(2.0);
    QCOMPARE(src.tilePixelSize(), 512);
    const QImage img = src.getTile(TileCoord{2, 1, 1});
    QCOMPARE(img.width(), 512);
    QCOMPARE(img.height(), 512);
    QVERIFY(!img.isNull());
}

void TestHiDpiDisplay::cartoRetinaUrlSeparatesCache()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    XYZTileSource src;
    src.setCacheDirectory(tmp.path());
    src.setPreset(BaseMapPreset::CartoVoyager);

    src.setPixelRatio(1.0);
    QVERIFY(!src.usesHiDpiTiles());
    const QString path1x = src.cacheFilePath();
    QVERIFY(path1x.contains(QStringLiteral("carto_voyager")));
    QVERIFY(!path1x.contains(QStringLiteral("@2x")));

    src.setPixelRatio(2.0);
    QVERIFY(src.usesHiDpiTiles());
    const QString path2x = src.cacheFilePath();
    QVERIFY(path2x.contains(QStringLiteral("carto_voyager@2x")));
    QVERIFY(path1x != path2x);

    src.setHiDpiTilesEnabled(false);
    QVERIFY(!src.usesHiDpiTiles());
    QCOMPARE(src.cacheFilePath(), path1x);
}

void TestHiDpiDisplay::rendererDisplaySetters()
{
    render::MapRenderer r;
    r.setPixelRatio(2.0);
    QCOMPARE(r.pixelRatio(), 2.0);
    r.setPixelRatio(9.0);
    QCOMPARE(r.pixelRatio(), 4.0);
    r.setLabelScale(1.5);
    QCOMPARE(r.labelScale(), 1.5);
    r.setTileZoomBias(1.0);
    QCOMPARE(r.tileZoomBias(), 1.0);
    r.setScreenLabelsEnabled(false);
    QVERIFY(!r.screenLabelsEnabled());
    QVERIFY(r.takeScreenLabels().isEmpty());
}

void TestHiDpiDisplay::mapWidgetDisplayScaleModes()
{
    qt::MapWidget w;
    QCOMPARE(w.displayScalePercent(), 0);
    QCOMPARE(w.effectivePixelRatio(), 1.0);
    QCOMPARE(w.effectiveLabelScale(), 1.0);

    w.setDisplayScalePercent(150);
    QCOMPARE(w.displayScalePercent(), 150);
    QVERIFY(std::abs(w.effectivePixelRatio() - 1.5) < 1e-6);
    QVERIFY(std::abs(w.effectiveLabelScale() - 1.5) < 1e-6);
    QVERIFY(std::abs(w.baseMapSource()->pixelRatio() - 1.5) < 1e-6);
    QVERIFY(std::abs(w.baseMapSource()->labelScale() - 1.5) < 1e-6);
    QVERIFY(std::abs(w.renderer()->pixelRatio() - 1.5) < 1e-6);

    w.setDisplayScaleMode(qt::MapWidget::DisplayScaleMode::Percent200);
    QCOMPARE(w.displayScalePercent(), 200);
    QVERIFY(std::abs(w.effectivePixelRatio() - 2.0) < 1e-6);

    w.setDisplayScaleMode(qt::MapWidget::DisplayScaleMode::Auto);
    QCOMPARE(w.displayScalePercent(), 0);
    QCOMPARE(w.effectivePixelRatio(), 1.0);
    QCOMPARE(w.baseMapSource()->tilePixelSize(), 256);
}

void TestHiDpiDisplay::mapWidgetLabelsSyncWithBaseMap()
{
    qt::MapWidget w;
    QVERIFY(w.screenSpaceLabelsEnabled());
    w.setScreenSpaceLabelsEnabled(false);
    QVERIFY(!w.screenSpaceLabelsEnabled());
    QVERIFY(!w.baseMapSource()->screenSpaceLabelsEnabled());
    QVERIFY(!w.renderer()->screenLabelsEnabled());
    w.setScreenSpaceLabelsEnabled(true);
    QVERIFY(w.screenSpaceLabelsEnabled());
    QVERIFY(w.baseMapSource()->screenSpaceLabelsEnabled());
    QVERIFY(w.renderer()->screenLabelsEnabled());
}

QTEST_MAIN(TestHiDpiDisplay)
#include "test_hidpi_display.moc"
