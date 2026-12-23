#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/ImageTileSource.h"

#include <QImage>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::source;
using namespace maplite::qt;

namespace {
QImage halfRedHalfBlue()
{
    QImage img(100, 100, QImage::Format_ARGB32);
    for (int y = 0; y < 100; ++y) {
        for (int x = 0; x < 100; ++x) {
            img.setPixelColor(x, y, x < 50 ? QColor(220, 20, 20) : QColor(20, 20, 220));
        }
    }
    return img;
}
} // namespace

class TestOlImageLayer : public QObject {
    Q_OBJECT
private slots:
    void imageSourceResamplesAndReprojects();
    void mapWidgetImageLayerRenders();
    void imageLayerHelpersValidateInputs();
};

void TestOlImageLayer::imageSourceResamplesAndReprojects()
{
    const QImage img = halfRedHalfBlue();
    ImageTileSource src;
    QVERIFY(!src.isValid());
    src.setImage(img);
    src.setExtent(Extent::world3857());
    src.setSourceProjection(QStringLiteral("EPSG:3857"));
    QVERIFY(src.isValid());
    QCOMPARE(src.projectionCode(), QStringLiteral("EPSG:3857"));
    QCOMPARE(src.tilePixelSize(), 256);
    const QImage tile = src.getTile(TileCoord{0, 0, 0});
    QCOMPARE(tile.size(), QSize(256, 256));
    const QColor left = tile.pixelColor(64, 128);
    const QColor right = tile.pixelColor(192, 128);
    QVERIFY(left.red() > 180 && left.blue() < 80);
    QVERIFY(right.blue() > 180 && right.red() < 80);
    // Memory cached path returns same tile.
    QVERIFY(!src.getMemoryCachedTile(TileCoord{0, 0, 0}).isNull());
    // Pixels outside the registered image extent remain transparent.
    ImageTileSource small;
    small.setImage(img);
    small.setExtent(Extent(0.0, 0.0, 1000000.0, 1000000.0));
    const QImage smallTile = small.getTile(TileCoord{0, 0, 0});
    QCOMPARE(smallTile.pixelColor(64, 64).alpha(), 0);
    QVERIFY(smallTile.pixelColor(129, 127).alpha() > 0);

    // Reprojection: 4326 image -> 3857 tiles.
    ImageTileSource src4326;
    src4326.setImage(img);
    src4326.setExtent(Extent::world4326());
    src4326.setSourceProjection(QStringLiteral("EPSG:4326"));
    src4326.setPixelRatio(2.0);
    QCOMPARE(src4326.tilePixelSize(), 512);
    const QImage rt = src4326.getTile(TileCoord{0, 0, 0});
    QCOMPARE(rt.size(), QSize(512, 512));
    const QColor rl = rt.pixelColor(128, 256);
    const QColor rr = rt.pixelColor(384, 256);
    QVERIFY(rl.red() > 180);
    QVERIFY(rr.blue() > 180);

    // requestTile emits tileReady synchronously and fills cache.
    int ready = 0;
    connect(&src, &ImageTileSource::tileReady, [&](TileCoord, QImage) { ++ready; });
    src.requestTile(TileCoord{1, 1, 0});
    QCOMPARE(ready, 1);
    QVERIFY(!src.getMemoryCachedTile(TileCoord{1, 1, 0}).isNull());
}

void TestOlImageLayer::mapWidgetImageLayerRenders()
{
    MapWidget w;
    w.resize(256, 256);
    w.map()->setViewportSize(256, 256);
    View* view = w.map()->view();
    view->setCenter(Coordinate(0.0, 0.0));
    view->setZoom(0.0);
    view->setRotation(0.0);
    const QImage img = halfRedHalfBlue();
    const QString id = w.addImageLayer(img, Extent::world3857(), QStringLiteral("EPSG:3857"),
                                      1.0, QStringLiteral("test-image"));
    QCOMPARE(id, QStringLiteral("test-image"));
    QVERIFY(w.map()->layerById(id) != nullptr);
    auto layer = std::dynamic_pointer_cast<layer::TileLayer>(w.map()->layerById(id));
    QVERIFY(layer);
    QVERIFY(layer->tileSource() != nullptr);
    auto src = dynamic_cast<ImageTileSource*>(layer->tileSource());
    QVERIFY(src != nullptr);
    QVERIFY(src->isValid());

    const QImage out = w.renderToImage(QSize(256, 256), 1.0);
    QVERIFY(!out.isNull());
    const QColor l = out.pixelColor(60, 128);
    const QColor r = out.pixelColor(196, 128);
    QVERIFY2(l.red() > l.blue() + 50, "left side of image layer should be reddish");
    QVERIFY2(r.blue() > r.red() + 50, "right side of image layer should be bluish");

    // 4326 source reprojected into 3857 world view.
    w.map()->removeLayer(id);
    const QString id2 = w.addImageLayer(img, Extent::world4326(), QStringLiteral("EPSG:4326"),
                                        1.0, QStringLiteral("test-image-4326"));
    QVERIFY(!id2.isEmpty());
    const QImage out2 = w.renderToImage(QSize(256, 256), 1.0);
    const QColor l2 = out2.pixelColor(60, 128);
    const QColor r2 = out2.pixelColor(196, 128);
    QVERIFY2(l2.red() > l2.blue() + 40, "reprojected 4326 image left should be reddish");
    QVERIFY2(r2.blue() > r2.red() + 40, "reprojected 4326 image right should be bluish");

    // Opacity applies on top of lower layers.
    w.map()->removeLayer(id2);
    const QString id3 = w.addImageLayer(img, Extent::world3857(), QStringLiteral("EPSG:3857"),
                                        0.5, QStringLiteral("test-image-half"));
    QVERIFY(!id3.isEmpty());
    auto layer3 = std::dynamic_pointer_cast<layer::TileLayer>(w.map()->layerById(id3));
    QVERIFY(layer3 && std::abs(layer3->opacity() - 0.5) < 1e-9);
}

void TestOlImageLayer::imageLayerHelpersValidateInputs()
{
    MapWidget w;
    w.resize(200, 200);
    QVERIFY(w.addImageLayer(QImage(), Extent::world3857()).isEmpty());
    QVERIFY(w.addImageLayer(halfRedHalfBlue(), Extent::empty()).isEmpty());
    QVERIFY(w.addImageFileLayer(QStringLiteral("/no/such/file.png"), Extent::world3857()).isEmpty());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.path() + QStringLiteral("/img.png");
    QVERIFY(halfRedHalfBlue().save(path));
    const QString id = w.addImageFileLayer(path, Extent::world3857(), QStringLiteral("EPSG:3857"),
                                           0.8, QStringLiteral("file-image"));
    QCOMPARE(id, QStringLiteral("file-image"));
    QVERIFY(w.map()->layerById(id) != nullptr);
    QVERIFY(w.map()->removeLayer(id));
    QVERIFY(w.map()->layerById(id) == nullptr);
}

QTEST_MAIN(TestOlImageLayer)
#include "test_ol_image_layer.moc"
