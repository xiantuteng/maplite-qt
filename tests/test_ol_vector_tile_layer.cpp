#include "maplite/core/Map.h"
#include "maplite/core/TileGrid.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/VectorTileSource.h"

#include <QImage>
#include <QPainter>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::source;

namespace {

format::MvtTile makeTile()
{
    format::MvtLayer layer;
    layer.name = QStringLiteral("demo");
    layer.extent = 4096;

    auto point = std::make_shared<Feature>(
        QStringLiteral("p1"),
        std::make_shared<geom::Point>(Coordinate(2048, 2048)));
    point->properties().insert(QStringLiteral("name"), QStringLiteral("center"));

    auto line = std::make_shared<Feature>(
        QStringLiteral("l1"),
        std::make_shared<geom::LineString>(
            QVector<Coordinate>{Coordinate(1000, 1000), Coordinate(3000, 3000)}));

    auto ring = QVector<Coordinate>{Coordinate(512, 512), Coordinate(3584, 512),
                                    Coordinate(3584, 3584), Coordinate(512, 3584),
                                    Coordinate(512, 512)};
    auto poly = std::make_shared<Feature>(
        QStringLiteral("poly1"),
        std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring}));

    layer.features = {point, line, poly};
    format::MvtTile tile;
    tile.layers = {layer};
    return tile;
}

QByteArray tileBytes()
{
    format::MvtFormat fmt;
    return fmt.writeTile(makeTile(), false);
}

} // namespace

class TestOlVectorTileLayer : public QObject {
    Q_OBJECT
private slots:
    void requestLifecycleAndCache();
    void failureRetryAndCancel();
    void rendersAsVectorLayerAndHitTests();
    void degreeTileGridProjection();
    void styleFunctionAndSourceLayerRouting();
};

void TestOlVectorTileLayer::requestLifecycleAndCache()
{
    source::VectorTileSource src;
    src.setUrlTemplate(QStringLiteral("mock://vt/{z}/{x}/{y}.pbf"));
    src.setDiskCacheEnabled(false);
    src.setMemoryCacheCapacity(8);
    QStringList urls;
    QVector<TileLoadCallback> callbacks;
    src.setTileLoadFunction([&](const TileCoord&, const QString& url, TileLoadCallback cb) {
        urls.append(url);
        callbacks.append(cb);
    });

    int loadStarted = 0, loadEnded = 0, tileStarted = 0, tileEnded = 0, ready = 0;
    QVector<QPair<int, int>> progress;
    connect(&src, &source::VectorTileSource::loadStarted, [&]() { ++loadStarted; });
    connect(&src, &source::VectorTileSource::loadEnded, [&]() { ++loadEnded; });
    connect(&src, &source::VectorTileSource::tileLoadStarted, [&](TileCoord) { ++tileStarted; });
    connect(&src, &source::VectorTileSource::tileLoadEnded, [&](TileCoord) { ++tileEnded; });
    connect(&src, &source::VectorTileSource::tileReady, [&](TileCoord) { ++ready; });
    connect(&src, &source::VectorTileSource::loadProgress, [&](int l, int t) {
        progress.append({l, t});
    });

    src.requestTile(TileCoord{1, 0, 0});
    QCOMPARE(urls.size(), 1);
    QCOMPARE(urls.first(), QStringLiteral("mock://vt/1/0/0.pbf"));
    QVERIFY(src.isLoading());
    QCOMPARE(src.pendingCount(), 1);
    QCOMPARE(loadStarted, 1);
    QCOMPARE(tileStarted, 1);

    const QByteArray bytes = tileBytes();
    urls.clear();
    callbacks.takeFirst()(bytes, QString());
    QTRY_COMPARE(ready, 1);
    QTRY_COMPARE(loadEnded, 1);
    QCOMPARE(tileEnded, 1);
    QVERIFY(progress.last() == qMakePair(1, 1));
    QVERIFY(src.hasTile(TileCoord{1, 0, 0}));
    QCOMPARE(src.getMemoryCachedTile(TileCoord{1, 0, 0}).layers.size(), 1);
    QCOMPARE(src.getTile(TileCoord{1, 0, 0}).layers.first().features.size(), 3);

    // Cached tile is not requested again.
    src.requestTile(TileCoord{1, 0, 0});
    QCOMPARE(urls.size(), 0); // already popped, no new call
    QCOMPARE(loadStarted, 1);
}

void TestOlVectorTileLayer::failureRetryAndCancel()
{
    source::VectorTileSource src;
    src.setUrlTemplate(QStringLiteral("mock://fail/{z}/{x}/{y}.pbf"));
    src.setDiskCacheEnabled(false);
    src.setRetryBackoff(30, 60);
    QVector<TileLoadCallback> callbacks;
    int calls = 0;
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        ++calls;
        callbacks.append(cb);
    });
    int failed = 0, ended = 0, retryRequested = 0;
    connect(&src, &source::VectorTileSource::tileFailed, [&](TileCoord, QString) { ++failed; });
    connect(&src, &source::VectorTileSource::loadEnded, [&]() { ++ended; });
    connect(&src, &source::VectorTileSource::tileRetryRequested, [&]() { ++retryRequested; });

    src.requestTile(TileCoord{2, 1, 1});
    QCOMPARE(calls, 1);
    callbacks.takeFirst()(QByteArray(), QStringLiteral("network down"));
    QTRY_COMPARE(failed, 1);
    QTRY_COMPARE(ended, 1);
    QVERIFY(!src.hasTile(TileCoord{2, 1, 1}));

    // Cooldown blocks immediate retry.
    src.requestTile(TileCoord{2, 1, 1});
    QCOMPARE(calls, 1);

    QTRY_VERIFY_WITH_TIMEOUT(retryRequested >= 1, 500);
    src.requestTile(TileCoord{2, 1, 1});
    QCoreApplication::processEvents();
    QCOMPARE(calls, 2);
    callbacks.takeFirst()(tileBytes(), QString());
    QTRY_VERIFY(src.hasTile(TileCoord{2, 1, 1}));

    // Cancel drops in-flight result and ends loading.
    src.requestTile(TileCoord{2, 0, 0});
    QCOMPARE(calls, 3);
    src.cancelPendingLoads();
    QVERIFY(!src.isLoading());
    callbacks.takeFirst()(tileBytes(), QString());
    QCoreApplication::processEvents();
    QTest::qWait(10);
    QVERIFY(!src.hasTile(TileCoord{2, 0, 0}));
}

void TestOlVectorTileLayer::rendersAsVectorLayerAndHitTests()
{
    source::VectorTileSource src;
    src.setUrlTemplate(QStringLiteral("mock://render/{z}/{x}/{y}.pbf"));
    src.setDiskCacheEnabled(false);
    src.setMemoryCacheCapacity(8);
    const QByteArray bytes = tileBytes();
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        cb(bytes, QString());
    });
    src.requestTile(TileCoord{0, 0, 0});
    QTRY_VERIFY(src.hasTile(TileCoord{0, 0, 0}));

    Map map;
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(0.0);
    map.view()->setMode(ViewMode::Mode2D);
    map.setViewportSize(256, 256);

    auto vtl = std::make_shared<layer::VectorTileLayer>();
    vtl->setId(QStringLiteral("mvt"));
    vtl->setSource(&src);
    style::Style st;
    st.fill->color = QColor(220, 30, 30, 255);
    st.stroke->color = QColor(220, 30, 30, 255);
    st.stroke->width = 2.0f;
    style::CircleStyle circle;
    circle.radius = 10.0f;
    circle.fill.color = QColor(220, 30, 30, 255);
    circle.stroke.color = QColor(220, 30, 30, 255);
    st.circle = circle;
    vtl->setStyle(st);
    map.addLayer(vtl);
    QCOMPARE(vtl->styleRevision(), quint64(2));

    render::MapCamera cam;
    cam.setViewportSize(QSize(256, 256));
    cam.updateFromView(*map.view());
    QImage img(256, 256, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        render::VectorStyleRenderer::paint(p, map, cam);
    }
    const QColor center = img.pixelColor(128, 128);
    QVERIFY2(center.alpha() > 0, "vector tile point should be painted at view center");
    QVERIFY(center.red() > center.green());

    // Non-transparent somewhere else due to polygon fill too.
    const QColor polyPx = img.pixelColor(100, 100);
    QVERIFY(polyPx.alpha() > 0);
    // Outside the polygon (far corner) remains transparent.
    QCOMPARE(img.pixelColor(2, 2).alpha(), 0);

    const auto hits = map.getFeaturesAtPixel(QPointF(128, 128), 6.0);
    QVERIFY(!hits.isEmpty());
    bool foundDemo = false;
    for (const auto& f : hits) {
        if (f && f->property(QStringLiteral("_sourceLayer")).toString() == QStringLiteral("demo")) {
            foundDemo = true;
        }
    }
    QVERIFY(foundDemo);
}

void TestOlVectorTileLayer::degreeTileGridProjection()
{
    source::VectorTileSource src;
    src.setProjectionCode(QStringLiteral("EPSG:4326"));
    src.setUrlTemplate(QStringLiteral("mock://deg/{z}/{x}/{y}.pbf"));
    src.setDiskCacheEnabled(false);
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        cb(tileBytes(), QString());
    });
    src.requestTile(TileCoord{0, 0, 0});
    QTRY_VERIFY(src.hasTile(TileCoord{0, 0, 0}));

    const TileGrid grid = src.effectiveTileGrid();
    QCOMPARE(src.tileGrid().resolutions().isEmpty(), true);
    const Extent te = grid.tileExtent(TileCoord{0, 0, 0});
    const auto features = src.featuresForTile(TileCoord{0, 0, 0});
    QVERIFY(features.size() >= 3);
    const auto* pt = dynamic_cast<const geom::Point*>(features.first()->geometry().get());
    QVERIFY(pt != nullptr);
    // Tile-local (2048,2048) maps to tile extent center (top-down y flip).
    QVERIFY(std::abs(pt->coordinate().x - te.center().x) < 1.0);
    QVERIFY(std::abs(pt->coordinate().y - te.center().y) < 1.0);
    QCOMPARE(features.first()->property(QStringLiteral("_sourceLayer")).toString(),
             QStringLiteral("demo"));

    // Custom tile grid (512px) is used as-is.
    source::VectorTileSource custom;
    custom.setTileGrid(TileGrid::createXYZ(Extent::world3857(), 10, 512));
    QCOMPARE(custom.effectiveTileGrid().tileSize(), 512);
    QCOMPARE(custom.effectiveTileGrid().maxZoom(), 10);
}

void TestOlVectorTileLayer::styleFunctionAndSourceLayerRouting()
{
    source::VectorTileSource src;
    src.setUrlTemplate(QStringLiteral("mock://style/{z}/{x}/{y}.pbf"));
    src.setDiskCacheEnabled(false);
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        cb(tileBytes(), QString());
    });
    src.requestTile(TileCoord{0, 0, 0});
    QTRY_VERIFY(src.hasTile(TileCoord{0, 0, 0}));

    layer::VectorTileLayer layer;
    layer.setSource(&src);
    int calls = 0;
    layer.setStyleFunction([&](const Feature& f, double) {
        ++calls;
        style::Style s;
        if (f.property(QStringLiteral("_sourceLayer")).toString() == QStringLiteral("demo")) {
            s.circle = style::CircleStyle{4.0f, style::Fill{QColor(0, 0, 255)}, style::Stroke{}};
        }
        return s;
    });
    const auto features = src.featuresForTile(TileCoord{0, 0, 0});
    QVERIFY(!features.isEmpty());
    const auto styles = layer.resolveStyles(*features.first(), 1.0);
    QVERIFY(calls >= 1);
    QVERIFY(styles.first().circle.has_value());
    QVERIFY(layer.styleRevision() >= 1);
}

QTEST_MAIN(TestOlVectorTileLayer)
#include "test_ol_vector_tile_layer.moc"
