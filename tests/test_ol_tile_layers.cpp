#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/render/MapRenderer.h"
#include "maplite/source/TileSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QBuffer>
#include <QImage>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::source;

namespace {

QByteArray tinyPng()
{
    QImage img(4, 4, QImage::Format_RGBA8888);
    img.fill(QColor(200, 120, 40));
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return bytes;
}

} // namespace

class TestOlTileLayers : public QObject {
    Q_OBJECT
private slots:
    void genericTileSourceBinding();
    void mapWidgetCompilesLayerConfigs();
    void layerGroupVisibilityAndOpacityPropagate();
    void rendererSortsTileLayersAndKeepsCompat();
};

void TestOlTileLayers::genericTileSourceBinding()
{
    XYZTileSource src;
    layer::TileLayer layer;
    layer.setTileSource(&src);
    QCOMPARE(layer.tileSource(), static_cast<TileSource*>(&src));
    QCOMPARE(layer.source(), &src);
    QCOMPARE(layer.layerType(), LayerType::Tile);

    // Old setSource API keeps working.
    XYZTileSource src2;
    layer.setSource(&src2);
    QCOMPARE(layer.tileSource(), static_cast<TileSource*>(&src2));
    QCOMPARE(layer.source(), &src2);
}

void TestOlTileLayers::mapWidgetCompilesLayerConfigs()
{
    qt::MapWidget w;
    const auto baseConfigs = w.tileLayerConfigs();
    QCOMPARE(baseConfigs.size(), 1);
    QCOMPARE(baseConfigs.first().id, QStringLiteral("basemap"));
    QCOMPARE(baseConfigs.first().source, static_cast<TileSource*>(w.baseMapSource()));
    QCOMPARE(baseConfigs.first().opacity, 1.0);

    auto* overlaySource = new XYZTileSource(&w);
    overlaySource->setDiskCacheEnabled(false);
    overlaySource->setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        cb(tinyPng(), QString());
    });
    auto overlay = std::make_shared<layer::TileLayer>();
    overlay->setId(QStringLiteral("overlay"));
    overlay->setTileSource(overlaySource);
    overlay->setOpacity(0.5);
    overlay->setZIndex(20);
    overlay->setMinZoom(5.0);
    overlay->setMaxZoom(12.0);
    w.map()->addLayer(overlay);

    // Two layers sharing one source.
    auto shared = std::make_shared<layer::TileLayer>();
    shared->setId(QStringLiteral("shared"));
    shared->setTileSource(overlaySource);
    shared->setZIndex(21);
    shared->setOpacity(0.25);
    w.map()->addLayer(shared);

    const auto cfg = w.tileLayerConfigs();
    QCOMPARE(cfg.size(), 3);
    QCOMPARE(cfg.at(0).id, QStringLiteral("basemap"));
    QCOMPARE(cfg.at(1).id, QStringLiteral("overlay"));
    QCOMPARE(cfg.at(2).id, QStringLiteral("shared"));
    QCOMPARE(cfg.at(1).source, static_cast<TileSource*>(overlaySource));
    QCOMPARE(cfg.at(2).source, static_cast<TileSource*>(overlaySource));
    QVERIFY(std::abs(cfg.at(1).opacity - 0.5) < 1e-9);
    QVERIFY(std::abs(cfg.at(2).opacity - 0.25) < 1e-9);
    QCOMPARE(cfg.at(1).minZoom, 5.0);
    QCOMPARE(cfg.at(1).maxZoom, 12.0);
    // Shared source requested once even if both layers ask for the same tile.
    // 栅格解码在线程池中异步完成。
    overlaySource->requestTile(TileCoord{2, 1, 1});
    QTRY_VERIFY_WITH_TIMEOUT(!overlaySource->getMemoryCachedTile(TileCoord{2, 1, 1}).isNull(),
                             2000);

    w.map()->removeLayer(QStringLiteral("shared"));
    QCOMPARE(w.tileLayerConfigs().size(), 2);
}

void TestOlTileLayers::layerGroupVisibilityAndOpacityPropagate()
{
    qt::MapWidget w;
    auto* groupSource = new XYZTileSource(&w);
    auto group = std::make_shared<layer::LayerGroup>();
    group->setId(QStringLiteral("grp"));
    group->setOpacity(0.5);
    group->setZIndex(15);
    auto child = std::make_shared<layer::TileLayer>();
    child->setId(QStringLiteral("child"));
    child->setTileSource(groupSource);
    child->setOpacity(0.8);
    child->setZIndex(15);
    group->addLayer(child);
    w.map()->addLayer(group);

    auto findChild = [&]() {
        for (const auto& c : w.tileLayerConfigs()) {
            if (c.id == QStringLiteral("child")) {
                return c;
            }
        }
        return render::MapRenderer::TileLayerConfig{};
    };
    auto c = findChild();
    QCOMPARE(c.id, QStringLiteral("child"));
    QVERIFY(std::abs(c.opacity - 0.4) < 1e-9);
    QCOMPARE(c.source, static_cast<TileSource*>(groupSource));

    group->setOpacity(0.25);
    QVERIFY(std::abs(findChild().opacity - 0.2) < 1e-9);

    group->setVisible(false);
    QCOMPARE(findChild().id, QString());
    group->setVisible(true);
    QCOMPARE(findChild().id, QStringLiteral("child"));

    child->setVisible(false);
    QCOMPARE(findChild().id, QString());
}

void TestOlTileLayers::rendererSortsTileLayersAndKeepsCompat()
{
    XYZTileSource s1;
    XYZTileSource s2;
    render::MapRenderer renderer;
    render::MapRenderer::TileLayerConfig high;
    high.id = QStringLiteral("high");
    high.source = &s1;
    high.zIndex = 30;
    high.opacity = 0.6;
    render::MapRenderer::TileLayerConfig low;
    low.id = QStringLiteral("low");
    low.source = &s2;
    low.zIndex = 5;
    renderer.setTileLayers({high, low});
    QCOMPARE(renderer.tileLayers().size(), 2);
    QCOMPARE(renderer.tileLayers().at(0).id, QStringLiteral("low"));
    QCOMPARE(renderer.tileLayers().at(1).id, QStringLiteral("high"));
    QVERIFY(std::abs(renderer.tileLayers().at(1).opacity - 0.6) < 1e-9);

    // Legacy setBaseMapSource replaces the stack with one layer.
    renderer.setBaseMapSource(&s2);
    QCOMPARE(renderer.tileLayers().size(), 1);
    QCOMPARE(renderer.tileLayers().first().source, static_cast<TileSource*>(&s2));
    renderer.updateTileTexture(TileCoord{1, 0, 0}, QImage()); // no GL: no-op safe
    renderer.clearTileTextures();
}

QTEST_MAIN(TestOlTileLayers)
#include "test_ol_tile_layers.moc"
