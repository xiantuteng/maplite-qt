#include "maplite/core/Map.h"
#include "maplite/layer/HeatmapLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/render/HeatmapRenderer.h"
#include "maplite/source/VectorSource.h"

#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

namespace {
QPointF pixelOf(const Map& map, double lon, double lat)
{
    return map.getPixelFromCoordinate(proj::fromLonLat(lon, lat));
}
} // namespace

class TestOlHeatmap : public QObject {
    Q_OBJECT
private slots:
    void renderDensityAndGradient();
    void weightsRadiusAndLimits();
    void mapWidgetRenderIncludesHeatmap();
};

void TestOlHeatmap::renderDensityAndGradient()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("p1"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    layer::HeatmapLayer layer;
    layer.setSource(&src);
    layer.setRadiusPx(30);
    layer.setBlur(0.5);
    layer.setGradient({{0.0, QColor(0, 0, 255, 0)}, {1.0, QColor(255, 0, 0, 255)}});
    render::MapCamera cam;
    cam.setViewportSize(QSize(200, 200));
    cam.updateFromView(*map.view());
    const QImage img = render::HeatmapRenderer::render(layer, map, cam, QSize(200, 200));
    QCOMPARE(img.size(), QSize(200, 200));
    const QColor center = img.pixelColor(100, 100);
    QVERIFY(center.alpha() > 100);
    QVERIFY(center.red() > center.blue());
    QCOMPARE(img.pixelColor(2, 2).alpha(), 0);
    const QColor nearEdge = img.pixelColor(100 + 20, 100);
    QVERIFY(nearEdge.alpha() > 0 && nearEdge.alpha() < center.alpha());

    // No source -> transparent.
    layer::HeatmapLayer empty;
    const QImage emptyImg = render::HeatmapRenderer::render(empty, map, cam, QSize(200, 200));
    QCOMPARE(emptyImg.pixelColor(100, 100).alpha(), 0);
}

void TestOlHeatmap::weightsRadiusAndLimits()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    render::MapCamera cam;
    cam.setViewportSize(QSize(200, 200));
    cam.updateFromView(*map.view());

    source::VectorSource lowSrc;
    auto low = std::make_shared<Feature>(QStringLiteral("p"),
                                         std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    low->properties().insert(QStringLiteral("weight"), 1.0);
    lowSrc.addFeature(low);
    layer::HeatmapLayer lowLayer;
    lowLayer.setSource(&lowSrc);
    lowLayer.setRadiusPx(24);
    lowLayer.setGradient({{0.0, QColor(255, 0, 0, 0)}, {1.0, QColor(255, 0, 0, 255)}});
    const QImage lowImg = render::HeatmapRenderer::render(lowLayer, map, cam, QSize(200, 200));
    const int lowAlpha = lowImg.pixelColor(100, 100).alpha();

    source::VectorSource highSrc;
    auto high = std::make_shared<Feature>(QStringLiteral("p"),
                                          std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    high->properties().insert(QStringLiteral("weight"), 5.0);
    highSrc.addFeature(high);
    layer::HeatmapLayer highLayer;
    highLayer.setSource(&highSrc);
    highLayer.setRadiusPx(24);
    highLayer.setGradient({{0.0, QColor(255, 0, 0, 0)}, {1.0, QColor(255, 0, 0, 255)}});
    highLayer.setMaxIntensity(1.0); // low weight saturates? force same max for comparison
    lowLayer.setMaxIntensity(1.0);
    const QImage low2 = render::HeatmapRenderer::render(lowLayer, map, cam, QSize(200, 200));
    const QImage high2 = render::HeatmapRenderer::render(highLayer, map, cam, QSize(200, 200));
    QVERIFY(low2.pixelColor(100, 100).alpha() > 0);
    QVERIFY(high2.pixelColor(100, 100).alpha() >= low2.pixelColor(100, 100).alpha());
    Q_UNUSED(lowAlpha);

    // Weight function overrides property.
    layer::HeatmapLayer fnLayer;
    fnLayer.setSource(&lowSrc);
    fnLayer.setWeightFunction([](const Feature&) { return 3.0; });
    fnLayer.setRadiusPx(24);
    fnLayer.setGradient({{0.0, QColor(0, 255, 0, 0)}, {1.0, QColor(0, 255, 0, 255)}});
    const QImage fnImg = render::HeatmapRenderer::render(fnLayer, map, cam, QSize(200, 200));
    const QColor fnCenter = fnImg.pixelColor(100, 100);
    QVERIFY(fnCenter.green() > 100);

    // Radius expands footprint.
    layer::HeatmapLayer small;
    small.setSource(&lowSrc);
    small.setRadiusPx(10);
    const QImage smallImg = render::HeatmapRenderer::render(small, map, cam, QSize(200, 200));
    QCOMPARE(smallImg.pixelColor(100 + 20, 100).alpha(), 0);
    layer::HeatmapLayer big;
    big.setSource(&lowSrc);
    big.setRadiusPx(60);
    const QImage bigImg = render::HeatmapRenderer::render(big, map, cam, QSize(200, 200));
    QVERIFY(bigImg.pixelColor(100 + 20, 100).alpha() > 0);

    // Zoom range respects layer min/max zoom.
    layer::HeatmapLayer zoomed;
    zoomed.setSource(&lowSrc);
    zoomed.setMinZoom(10.0);
    zoomed.setRadiusPx(20);
    const QImage zoomedImg = render::HeatmapRenderer::render(zoomed, map, cam, QSize(200, 200));
    QCOMPARE(zoomedImg.pixelColor(100, 100).alpha(), 0);
}

void TestOlHeatmap::mapWidgetRenderIncludesHeatmap()
{
    MapWidget w;
    w.resize(160, 160);
    w.map()->setViewportSize(160, 160);
    w.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w.map()->view()->setZoom(2.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("p"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    auto layer = std::make_shared<layer::HeatmapLayer>();
    layer->setSource(&src);
    layer->setRadiusPx(30);
    layer->setGradient({{0.0, QColor(255, 0, 255, 0)}, {1.0, QColor(255, 0, 255, 255)}});
    w.map()->addLayer(layer);
    const QImage img = w.renderToImage(QSize(160, 160), 1.0);
    const QColor center = img.pixelColor(80, 80);
    QVERIFY(center.alpha() > 50);
    QVERIFY(center.red() > 100 && center.blue() > 100);
    layer->setVisible(false);
    const QImage hidden = w.renderToImage(QSize(160, 160), 1.0);
    QVERIFY(!(hidden.pixelColor(80, 80).red() > 200 && hidden.pixelColor(80, 80).blue() > 200
              && hidden.pixelColor(80, 80).green() < 80));
}

QTEST_MAIN(TestOlHeatmap)
#include "test_ol_heatmap.moc"
