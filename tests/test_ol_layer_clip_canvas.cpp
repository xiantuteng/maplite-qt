#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/CanvasTileSource.h"
#include "maplite/source/VectorSource.h"

#include <QImage>
#include <QPainter>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::source;
using namespace maplite::qt;

class TestOlLayerClipCanvas : public QObject {
    Q_OBJECT
private slots:
    void canvasTileSource();
    void canvasLayerCustomRendererAndGridDebug();
    void vectorLayerClipAndExtentLimit();
    void tileLayerClipSwipeAndMagnifier();
};

void TestOlLayerClipCanvas::canvasTileSource()
{
    CanvasTileSource src;
    QVERIFY(!src.hasRenderFunction());
    QVERIFY(src.getTile(TileCoord{1, 0, 0}).isNull());
    int calls = 0;
    src.setRenderFunction([&](const TileCoord& c, int size) {
        ++calls;
        QImage img(size, size, QImage::Format_ARGB32);
        img.fill(c.x == 0 ? QColor(255, 0, 0) : QColor(0, 0, 255));
        return img;
    });
    QVERIFY(src.hasRenderFunction());
    const QImage t0 = src.getTile(TileCoord{1, 0, 0});
    QCOMPARE(t0.size(), QSize(256, 256));
    QCOMPARE(t0.pixelColor(10, 10), QColor(255, 0, 0));
    QCOMPARE(calls, 1);
    QCOMPARE(src.getTile(TileCoord{1, 0, 0}).size(), QSize(256, 256));
    QCOMPARE(calls, 1); // cache hit
    QCOMPARE(src.getTile(TileCoord{1, 1, 0}).pixelColor(10, 10), QColor(0, 0, 255));
    QCOMPARE(calls, 2);
    QVERIFY(!src.getMemoryCachedTile(TileCoord{1, 0, 0}).isNull());
    src.setPixelRatio(2.0);
    QCOMPARE(src.tilePixelSize(), 512);
    QCOMPARE(src.getTile(TileCoord{1, 0, 0}).size(), QSize(512, 512));
    QCOMPARE(calls, 3);
    int ready = 0;
    connect(&src, &CanvasTileSource::tileReady, [&](TileCoord, QImage) { ++ready; });
    src.requestTile(TileCoord{2, 1, 1});
    QCOMPARE(ready, 1);
    QVERIFY(!src.getMemoryCachedTile(TileCoord{2, 1, 1}).isNull());
}

void TestOlLayerClipCanvas::canvasLayerCustomRendererAndGridDebug()
{
    MapWidget w;
    w.resize(200, 120);
    w.map()->setViewportSize(200, 120);
    w.map()->view()->setCenter(Coordinate(0, 0));
    w.map()->view()->setZoom(0.0);
    const QString id = w.addCanvasTileLayer(
        QStringLiteral("canvas-test"),
        [](const TileCoord&, int size) {
            QImage img(size, size, QImage::Format_ARGB32);
            img.fill(QColor(20, 200, 40));
            return img;
        }, 1.0, 5);
    QCOMPARE(id, QStringLiteral("canvas-test"));
    QVERIFY(w.map()->layerById(id) != nullptr);
    const QImage out = w.renderToImage(QSize(200, 120), 1.0);
    const QColor center = out.pixelColor(100, 60);
    QVERIFY(center.green() > 150 && center.red() < 80);

    int renderCalls = 0;
    QVERIFY(w.setCustomLayerRenderer(
        QStringLiteral("overlay"),
        [&](QPainter& p, const QSize& size, const render::MapCamera&) {
            ++renderCalls;
            p.fillRect(QRect(0, 0, 20, 20), QColor(255, 0, 0));
            Q_UNUSED(size);
        }));
    const QImage out2 = w.renderToImage(QSize(200, 120), 1.0);
    QCOMPARE(renderCalls, 1);
    const QColor corner = out2.pixelColor(5, 5);
    QVERIFY(corner.red() > 200 && corner.green() < 80);
    QVERIFY(w.removeCustomLayerRenderer(QStringLiteral("overlay")));
    QVERIFY(!w.removeCustomLayerRenderer(QStringLiteral("overlay")));
    w.setTileGridDebugEnabled(true);
    QVERIFY(w.tileGridDebugEnabled());
    w.setTileGridDebugEnabled(false);
    QVERIFY(!w.tileGridDebugEnabled());
    QVERIFY(w.addCanvasTileLayer(QStringLiteral("bad"), {}).isEmpty());
}

void TestOlLayerClipCanvas::vectorLayerClipAndExtentLimit()
{
    Map map;
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(0.0);
    map.view()->setRotation(0.0);
    map.setViewportSize(200, 200);
    source::VectorSource src;
    auto poly = std::make_shared<Feature>(
        QStringLiteral("poly"),
        std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{
            {Coordinate(-12000000, -12000000), Coordinate(12000000, -12000000),
             Coordinate(12000000, 12000000), Coordinate(-12000000, 12000000),
             Coordinate(-12000000, -12000000)}}));
    src.addFeature(poly);
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setId(QStringLiteral("vec"));
    layer->setSource(&src);
    style::Style st;
    st.fill = style::Fill{QColor(0, 0, 255)};
    st.stroke.reset();
    layer->setStyle(st);
    map.addLayer(layer);

    render::MapCamera cam;
    cam.setViewportSize(QSize(200, 200));
    cam.updateFromView(*map.view());
    auto render = [&]() {
        QImage img(200, 200, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        render::VectorStyleRenderer::paint(p, map, cam);
        p.end();
        return img;
    };
    QImage full = render();
    QVERIFY(full.pixelColor(40, 100).alpha() > 0);
    QVERIFY(full.pixelColor(160, 100).alpha() > 0);

    // Viewport clip (left half) clips the vector layer.
    layer->setViewportClip(QRectF(0.0, 0.0, 0.5, 1.0));
    QImage clipped = render();
    QVERIFY(clipped.pixelColor(40, 100).alpha() > 0);
    QCOMPARE(clipped.pixelColor(160, 100).alpha(), 0);
    layer->clearViewportClip();

    // Polygon clip geometry (left half in map coords).
    auto clip = std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{
        {Coordinate(-15000000, -15000000), Coordinate(0, -15000000),
         Coordinate(0, 15000000), Coordinate(-15000000, 15000000),
         Coordinate(-15000000, -15000000)}});
    layer->setClipGeometry(clip);
    QImage polyClipped = render();
    QVERIFY(polyClipped.pixelColor(40, 100).alpha() > 0);
    QCOMPARE(polyClipped.pixelColor(160, 100).alpha(), 0);
    layer->clearClipGeometry();
    full = render();
    QVERIFY(full.pixelColor(160, 100).alpha() > 0);

    // Extent limit skips rendering and hit testing outside.
    layer->setExtentLimit(Extent(-1000.0, -1000.0, 1000.0, 1000.0));
    QImage extClipped = render();
    QCOMPARE(extClipped.pixelColor(40, 100).alpha(), 0);
    QVERIFY(map.getFeaturesAtPixel(QPointF(40, 100), 6.0).isEmpty());
    layer->clearExtentLimit();
    full = render();
    QVERIFY(full.pixelColor(40, 100).alpha() > 0);
}

void TestOlLayerClipCanvas::tileLayerClipSwipeAndMagnifier()
{
    MapWidget w;
    w.resize(200, 100);
    w.map()->setViewportSize(200, 100);
    w.map()->view()->setCenter(Coordinate(0, 0));
    w.map()->view()->setZoom(0.0);
    const QString id = w.addCanvasTileLayer(
        QStringLiteral("swipe-layer"),
        [](const TileCoord&, int size) {
            QImage img(size, size, QImage::Format_ARGB32);
            img.fill(QColor(255, 120, 0));
            return img;
        });
    QVERIFY(!id.isEmpty());
    QVERIFY(w.map()->layerById(id) != nullptr);
    QImage full = w.renderToImage(QSize(200, 100), 1.0);
    QVERIFY(full.pixelColor(150, 50).red() > 200 && full.pixelColor(150, 50).green() < 180);

    QVERIFY(w.setLayerSwipe(id, 0.5, Qt::Vertical));
    QImage half = w.renderToImage(QSize(200, 100), 1.0);
    const QColor left = half.pixelColor(30, 50);
    const QColor right = half.pixelColor(170, 50);
    QVERIFY(left.red() > 200);
    QVERIFY(!(right.red() > 200 && right.green() < 180));

    QVERIFY(w.setLayerSwipe(id, 0.5, Qt::Horizontal));
    QImage halfH = w.renderToImage(QSize(200, 100), 1.0);
    QVERIFY(halfH.pixelColor(100, 10).red() > 200);
    QVERIFY(!(halfH.pixelColor(100, 80).red() > 200));

    QVERIFY(w.setLayerViewportClip(id, QRectF(0.25, 0.25, 0.5, 0.5)));
    QImage box = w.renderToImage(QSize(200, 100), 1.0);
    QVERIFY(box.pixelColor(100, 50).red() > 200);
    QVERIFY(!(box.pixelColor(10, 50).red() > 200));

    QVERIFY(w.setLayerExtentLimit(id, Extent(-100, -100, 100, 100)));
    QVERIFY(w.clearLayerClipping(id));
    QVERIFY(!w.setLayerSwipe(QStringLiteral("missing"), 0.5));

    QVERIFY(w.setMagnifierEnabled(true));
    QVERIFY(w.magnifierEnabled());
    QVERIFY(w.magnifierWidget() != nullptr);
    w.setMagnifierCenter(QPointF(100, 50));
    w.setMagnifierOptions(70.0, 3.0);
    QCOMPARE(w.magnifierWidget()->size(), QSize(140, 140));
    w.refreshMagnifier();
    QVERIFY(w.magnifierWidget()->isVisibleTo(&w));
    QVERIFY(w.setMagnifierEnabled(false));
    QVERIFY(!w.magnifierEnabled());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QVERIFY(w.magnifierWidget() == nullptr);
}

QTEST_MAIN(TestOlLayerClipCanvas)
#include "test_ol_layer_clip_canvas.moc"
