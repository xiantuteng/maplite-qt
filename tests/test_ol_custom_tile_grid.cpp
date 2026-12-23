#include "maplite/core/Map.h"
#include "maplite/core/TileGrid.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/CanvasTileSource.h"
#include "maplite/source/ImageTileSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QtTest>
#include <set>
#include <tuple>

using namespace maplite;
using namespace maplite::source;
using namespace maplite::qt;

class TestOlCustomTileGrid : public QObject {
    Q_OBJECT
private slots:
    void gridConfigOnSources();
    void rendererUsesCustom512Grid();
};

void TestOlCustomTileGrid::gridConfigOnSources()
{
    const TileGrid grid512 = TileGrid::createXYZ(Extent::world3857(), 10, 512);
    XYZTileSource xyz;
    xyz.setTileGrid(grid512);
    QCOMPARE(xyz.tileGrid().tileSize(), 512);
    QCOMPARE(xyz.tileGrid().maxZoom(), 10);
    QCOMPARE(xyz.tileGrid().resolution(0), grid512.resolution(0));

    CanvasTileSource canvas;
    canvas.setTileGrid(grid512);
    canvas.setProjectionCode(QStringLiteral("EPSG:4326"));
    QCOMPARE(canvas.tileGrid().tileSize(), 512);
    QCOMPARE(canvas.projectionCode(), QStringLiteral("EPSG:4326"));

    ImageTileSource img;
    img.setTileGrid(grid512);
    QCOMPARE(img.tileGrid().tileSize(), 512);
    const TileGrid geo = TileGrid::createForProjection(QStringLiteral("EPSG:4326"));
    QCOMPARE(geo.resolution(0), 180.0 / 256.0);
    QCOMPARE(geo.tileSize(), 256);
}

void TestOlCustomTileGrid::rendererUsesCustom512Grid()
{
    // With a 512px grid, at zoom 1 the displayed zoom maps to grid z=0 (1 tile covering world)
    // whereas the default 256px grid requests z=1 tiles.
    std::set<std::tuple<int, int, int>> customCoords;
    auto* customSrc = new CanvasTileSource();
    customSrc->setTileGrid(TileGrid::createXYZ(Extent::world3857(), 10, 512));
    customSrc->setRenderFunction([&](const TileCoord& c, int size) {
        customCoords.insert({c.z, c.x, c.y});
        QImage img(size, size, QImage::Format_ARGB32);
        img.fill(QColor(0, 180, 0));
        return img;
    });
    MapWidget w;
    w.resize(200, 200);
    w.map()->setViewportSize(200, 200);
    w.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w.map()->view()->setZoom(1.0);
    auto layer = std::make_shared<layer::TileLayer>();
    layer->setId(QStringLiteral("custom512"));
    layer->setTileSource(customSrc);
    layer->setZIndex(10);
    w.map()->addLayer(layer);
    const QImage out = w.renderToImage(QSize(200, 200), 1.0);
    QVERIFY(out.pixelColor(100, 100).green() > 150);
    QVERIFY(!customCoords.empty());
    for (const auto& c : customCoords) {
        QCOMPARE(std::get<0>(c), 0);
        QCOMPARE(std::get<1>(c), 0);
        QCOMPARE(std::get<2>(c), 0);
    }

    // Default 256 grid requests z=1 tiles at zoom 1.
    std::set<std::tuple<int, int, int>> defaultCoords;
    auto* defaultSrc = new CanvasTileSource();
    defaultSrc->setRenderFunction([&](const TileCoord& c, int size) {
        defaultCoords.insert({c.z, c.x, c.y});
        QImage img(size, size, QImage::Format_ARGB32);
        img.fill(QColor(0, 100, 200));
        return img;
    });
    MapWidget w2;
    w2.resize(200, 200);
    w2.map()->setViewportSize(200, 200);
    w2.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w2.map()->view()->setZoom(1.0);
    auto layer2 = std::make_shared<layer::TileLayer>();
    layer2->setId(QStringLiteral("default256"));
    layer2->setTileSource(defaultSrc);
    layer2->setZIndex(10);
    w2.map()->addLayer(layer2);
    const QImage out2 = w2.renderToImage(QSize(200, 200), 1.0);
    QVERIFY(out2.pixelColor(100, 100).blue() > 150);
    QVERIFY(!defaultCoords.empty());
    for (const auto& c : defaultCoords) {
        QCOMPARE(std::get<0>(c), 1);
    }
    QVERIFY(defaultCoords.size() >= 1);
}

QTEST_MAIN(TestOlCustomTileGrid)
#include "test_ol_custom_tile_grid.moc"
