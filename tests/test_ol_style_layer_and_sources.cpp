#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/feature/Style.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/ClusterSource.h"
#include "maplite/source/TileWMSSource.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/VectorTileSource.h"

#include <QtTest>
#include <QUrl>
#include <QUrlQuery>
#include <cmath>

using namespace maplite;

class TestOlStyleLayerAndSources : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void strokeDashAndRegularShape();
    void vectorLayerStyleResolution();
    void vectorTileLayerBindsSource();
    void layerGroupRecursiveVisibility();
    void vectorSourceClosestAndForEach();
    void clusterAndDeclustering();
    void tileWms111And130AxisOrder();
    void layerGroupRejectsCycles();
    void mapLayerByIdFindsNestedLayers();
    void clusterWeightedCentroid();
    void tileWmsCaseInsensitiveAndExistingQuery();
    void styleFourFieldAggregateInit();
};

void TestOlStyleLayerAndSources::initTestCase()
{
    qt::registerMetaTypes();
    proj::ProjectionRegistry::instance().ensureBuiltIns();
}

void TestOlStyleLayerAndSources::strokeDashAndRegularShape()
{
    style::Stroke stroke;
    stroke.lineDash = {4.f, 2.f};
    stroke.lineCap = Qt::FlatCap;
    stroke.lineJoin = Qt::MiterJoin;
    QCOMPARE(stroke.lineDash.size(), 2);
    QCOMPARE(stroke.lineCap, Qt::FlatCap);
    QCOMPARE(stroke.lineJoin, Qt::MiterJoin);

    style::RegularShapeStyle star;
    star.points = 5;
    star.radius = 10.f;
    star.radius2 = 4.f;
    star.angle = 0.3f;
    style::Style s;
    s.regularShape = star;
    QVERIFY(s.regularShape.has_value());
    QCOMPARE(s.regularShape->points, 5);
}

void TestOlStyleLayerAndSources::vectorLayerStyleResolution()
{
    layer::VectorLayer layer;
    style::Style base;
    base.fill = style::Fill{QColor(Qt::red)};
    layer.setStyle(base);
    QCOMPARE(layer.style().fill->color, QColor(Qt::red));

    Feature f(QStringLiteral("a"), std::make_shared<geom::Point>(0, 0));
    QCOMPARE(layer.resolveStyle(f, 1.0).fill->color, QColor(Qt::red));

    layer.setStyleFunction([](const Feature&, double resolution) {
        style::Style s;
        s.circle = style::CircleStyle{};
        s.circle->radius = resolution > 10.0 ? 3.f : 8.f;
        return s;
    });
    QCOMPARE(layer.resolveStyle(f, 20.0).circle->radius, 3.f);
    QCOMPARE(layer.resolveStyle(f, 1.0).circle->radius, 8.f);

    style::Style own;
    own.fill = style::Fill{QColor(Qt::green)};
    f.setStyle(own);
    QCOMPARE(layer.resolveStyle(f, 1.0).fill->color, QColor(Qt::green));
}

void TestOlStyleLayerAndSources::vectorTileLayerBindsSource()
{
    source::VectorTileSource src;
    layer::VectorTileLayer layer;
    QVERIFY(layer.source() == nullptr);
    layer.setSource(&src);
    QCOMPARE(layer.source(), &src);
}

void TestOlStyleLayerAndSources::layerGroupRecursiveVisibility()
{
    auto root = std::make_shared<layer::LayerGroup>();
    root->setOpacity(0.5);
    auto nested = std::make_shared<layer::LayerGroup>();
    nested->setId(QStringLiteral("nested"));
    nested->setOpacity(0.5);
    auto leaf = std::make_shared<layer::VectorLayer>();
    leaf->setId(QStringLiteral("leaf"));
    leaf->setOpacity(0.5);
    nested->addLayer(leaf);
    root->addLayer(nested);

    QVERIFY(root->effectiveVisible());
    QCOMPARE(root->effectiveOpacity(), 0.5);
    QVERIFY(root->effectiveVisible(leaf.get()));
    QVERIFY(std::abs(root->effectiveOpacity(leaf.get()) - 0.125) < 1e-12);

    nested->setVisible(false);
    QVERIFY(!root->effectiveVisible(leaf.get()));
    QCOMPARE(root->effectiveOpacity(leaf.get()), 0.0);

    nested->setVisible(true);
    root->setVisible(false);
    QVERIFY(!root->effectiveVisible(leaf.get()));

    QVERIFY(root->removeLayer(QStringLiteral("nested")));
    QCOMPARE(root->layerCount(), 0);
}

void TestOlStyleLayerAndSources::vectorSourceClosestAndForEach()
{
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(QStringLiteral("a"), std::make_shared<geom::Point>(0, 0)));
    src.addFeature(std::make_shared<Feature>(QStringLiteral("b"), std::make_shared<geom::Point>(10, 0)));
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("line"),
        std::make_shared<geom::LineString>(QVector<Coordinate>{Coordinate(0, 5), Coordinate(10, 5)})));

    int count = 0;
    src.forEachFeatureInExtent(Extent(-1, -1, 1, 1), [&](const std::shared_ptr<Feature>&) { ++count; });
    QCOMPARE(count, 1);

    auto closest = src.getClosestFeatureToCoordinate(Coordinate(9.5, 0.1));
    QVERIFY(closest);
    QCOMPARE(closest->id(), QStringLiteral("b"));

    auto closestLine = src.getClosestFeatureToCoordinate(Coordinate(5, 5.2));
    QVERIFY(closestLine);
    QCOMPARE(closestLine->id(), QStringLiteral("line"));
}

void TestOlStyleLayerAndSources::clusterAndDeclustering()
{
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(QStringLiteral("p1"), std::make_shared<geom::Point>(0, 0)));
    src.addFeature(std::make_shared<Feature>(QStringLiteral("p2"), std::make_shared<geom::Point>(5, 0)));
    src.addFeature(std::make_shared<Feature>(QStringLiteral("p3"), std::make_shared<geom::Point>(100, 0)));

    source::ClusterSource cluster;
    cluster.setDistancePx(20.0);
    cluster.setSource(&src);
    QCOMPARE(cluster.source(), &src);

    cluster.updateForResolution(1.0); // 5 map units = 5 px < 20 => p1/p2 cluster
    int clusters = 0;
    int singles = 0;
    for (const auto& f : cluster.features()) {
        const int n = f->property(QStringLiteral("features"), 1).toInt();
        if (n > 1) {
            ++clusters;
            QCOMPARE(n, 2);
            const QStringList ids = f->property(QStringLiteral("featureIds")).toStringList();
            QVERIFY(ids.contains(QStringLiteral("p1")));
            QVERIFY(ids.contains(QStringLiteral("p2")));
        } else {
            ++singles;
        }
    }
    QCOMPARE(clusters, 1);
    QCOMPARE(singles, 1);

    cluster.updateForResolution(0.1); // 5 map units = 50 px > 20 => decluster
    QCOMPARE(cluster.count(), 3);
    for (const auto& f : cluster.features()) {
        QCOMPARE(f->property(QStringLiteral("features"), 1).toInt(), 1);
    }
}

void TestOlStyleLayerAndSources::tileWms111And130AxisOrder()
{
    source::TileWMSSource wms;
    wms.setUrl(QStringLiteral("https://example.com/wms"));
    QVariantMap params;
    params.insert(QStringLiteral("LAYERS"), QStringLiteral("topo"));
    params.insert(QStringLiteral("STYLES"), QString());
    params.insert(QStringLiteral("FORMAT"), QStringLiteral("image/png"));
    params.insert(QStringLiteral("TRANSPARENT"), QStringLiteral("TRUE"));
    params.insert(QStringLiteral("VERSION"), QStringLiteral("1.1.1"));
    wms.setParams(params);

    const proj::Projection geo = proj::ProjectionRegistry::instance().get(QStringLiteral("EPSG:4326"));
    TileCoord tile;
    tile.z = 0;
    tile.x = 0;
    tile.y = 0;
    const QString url111 = wms.getTileUrl(tile, geo, 256);
    QVERIFY(url111.contains(QStringLiteral("SRS=EPSG:4326")) || url111.contains(QStringLiteral("SRS=EPSG%3A4326")));
    QVERIFY(!url111.contains(QStringLiteral("CRS=")));
    QUrl u111(url111);
    QUrlQuery q111(u111);
    const QString bbox111 = q111.queryItemValue(QStringLiteral("BBOX"));
    const QStringList p111 = bbox111.split(QLatin1Char(','));
    QCOMPARE(p111.size(), 4);
    // 1.1.1 keeps lon/lat: minX,minY,maxX,maxY
    QVERIFY(p111[0].toDouble() < p111[2].toDouble());
    QVERIFY(std::abs(p111[0].toDouble() + 180.0) < 1e-6);

    wms.setParam(QStringLiteral("VERSION"), QStringLiteral("1.3.0"));
    const QString url130 = wms.getTileUrl(tile, geo, 256);
    QVERIFY(url130.contains(QStringLiteral("CRS=EPSG:4326")) || url130.contains(QStringLiteral("CRS=EPSG%3A4326")));
    QUrl u130(url130);
    QUrlQuery q130(u130);
    const QString bbox130 = q130.queryItemValue(QStringLiteral("BBOX"));
    const QStringList p130 = bbox130.split(QLatin1Char(','));
    QCOMPARE(p130.size(), 4);
    // 1.3.0 EPSG:4326 flips to lat/lon: minY first.
    QVERIFY(std::abs(p130[0].toDouble() + 90.0) < 1e-6 || std::abs(p130[0].toDouble() - (-90.0)) < 1e-6);
    QVERIFY(std::abs(p130[1].toDouble() + 180.0) < 1e-6);

    const proj::Projection merc = proj::ProjectionRegistry::instance().get(QStringLiteral("EPSG:3857"));
    const QString urlMerc = wms.getTileUrl(tile, merc, 256);
    QUrlQuery qMerc{QUrl(urlMerc)};
    const QStringList pm = qMerc.queryItemValue(QStringLiteral("BBOX")).split(QLatin1Char(','));
    QCOMPARE(pm.size(), 4);
    // 3857 is never axis-flipped.
    QVERIFY(pm[0].toDouble() < pm[2].toDouble());
}

void TestOlStyleLayerAndSources::layerGroupRejectsCycles()
{
    auto a = std::make_shared<layer::LayerGroup>();
    auto b = std::make_shared<layer::LayerGroup>();
    auto c = std::make_shared<layer::LayerGroup>();
    a->addLayer(nullptr);
    QCOMPARE(a->layerCount(), 0);
    a->addLayer(a);
    QCOMPARE(a->layerCount(), 0);

    a->addLayer(b);
    b->addLayer(c);
    QCOMPARE(a->layerCount(), 1);
    QCOMPARE(b->layerCount(), 1);

    c->addLayer(a); // 间接祖先环
    QCOMPARE(c->layerCount(), 0);
    b->addLayer(a);
    QCOMPARE(b->layerCount(), 1);
}

void TestOlStyleLayerAndSources::mapLayerByIdFindsNestedLayers()
{
    Map map;
    auto group = std::make_shared<layer::LayerGroup>();
    group->setId(QStringLiteral("group"));
    auto nested = std::make_shared<layer::LayerGroup>();
    nested->setId(QStringLiteral("nested"));
    auto leaf = std::make_shared<layer::VectorLayer>();
    leaf->setId(QStringLiteral("leaf"));
    nested->addLayer(leaf);
    group->addLayer(nested);
    map.addLayer(group);

    QVERIFY(map.layerById(QStringLiteral("group")));
    QVERIFY(map.layerById(QStringLiteral("nested")));
    QCOMPARE(map.layerById(QStringLiteral("leaf"))->id(), QStringLiteral("leaf"));
    QVERIFY(map.layerById(QStringLiteral("missing")) == nullptr);
}

void TestOlStyleLayerAndSources::clusterWeightedCentroid()
{
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(QStringLiteral("a"), std::make_shared<geom::Point>(0, 0)));
    src.addFeature(std::make_shared<Feature>(QStringLiteral("b"), std::make_shared<geom::Point>(0.1, 0)));
    src.addFeature(std::make_shared<Feature>(QStringLiteral("c"), std::make_shared<geom::Point>(0.2, 0)));
    src.addFeature(std::make_shared<Feature>(QStringLiteral("d"), std::make_shared<geom::Point>(10, 0)));

    source::ClusterSource cluster;
    cluster.setDistancePx(5.0);
    cluster.setMinDistancePx(15.0);
    cluster.setSource(&src);
    cluster.updateForResolution(1.0);

    QCOMPARE(cluster.count(), 1);
    const auto& f = cluster.features().first();
    QCOMPARE(f->property(QStringLiteral("features"), 0).toInt(), 4);
    const auto* pt = static_cast<geom::Point*>(f->geometry().get());
    // 3 个点簇质心约 0.1，与 (10,0) 单点按 3:1 加权 => x ≈ 2.575
    QVERIFY(std::abs(pt->coordinate().x - 2.575) < 1e-6);
    QVERIFY(std::abs(pt->coordinate().y) < 1e-9);
}

void TestOlStyleLayerAndSources::tileWmsCaseInsensitiveAndExistingQuery()
{
    source::TileWMSSource wms;
    wms.setUrl(QStringLiteral("https://example.com/wms?LAYERS=old&foo=bar&VERSION=1.3.0"));
    QVariantMap params;
    params.insert(QStringLiteral("layers"), QStringLiteral("topo"));
    params.insert(QStringLiteral("version"), QStringLiteral("1.1.1"));
    params.insert(QStringLiteral("FORMAT"), QStringLiteral("image/png"));
    wms.setParams(params);

    const proj::Projection geo = proj::ProjectionRegistry::instance().get(QStringLiteral("EPSG:4326"));
    TileCoord tile;
    tile.z = 0;
    tile.x = 0;
    tile.y = 0;
    const QString url = wms.getTileUrl(tile, geo, 256);
    QUrl parsed(url);
    QUrlQuery query(parsed);

    QCOMPARE(query.queryItemValue(QStringLiteral("VERSION")), QStringLiteral("1.1.1"));
    QVERIFY(url.contains(QStringLiteral("SRS=")) || url.contains(QStringLiteral("SRS%3D"))
            || query.hasQueryItem(QStringLiteral("SRS")));
    QVERIFY(!query.hasQueryItem(QStringLiteral("CRS")));
    QCOMPARE(query.allQueryItemValues(QStringLiteral("LAYERS")).size()
                 + query.allQueryItemValues(QStringLiteral("layers")).size(),
             1);
    QCOMPARE(query.queryItemValue(QStringLiteral("foo")), QStringLiteral("bar"));
    QCOMPARE(query.allQueryItemValues(QStringLiteral("VERSION")).size()
                 + query.allQueryItemValues(QStringLiteral("version")).size(),
             1);
}

void TestOlStyleLayerAndSources::styleFourFieldAggregateInit()
{
    style::Fill fill;
    fill.color = QColor(Qt::red);
    style::Stroke stroke;
    stroke.width = 2.f;
    style::CircleStyle circle;
    circle.radius = 9.f;
    style::TextStyle text;
    text.text = QStringLiteral("ok");
    style::Style s{fill, stroke, circle, text};
    QVERIFY(s.fill.has_value());
    QCOMPARE(s.fill->color, QColor(Qt::red));
    QVERIFY(s.stroke.has_value());
    QCOMPARE(s.stroke->width, 2.f);
    QVERIFY(s.circle.has_value());
    QCOMPARE(s.circle->radius, 9.f);
    QVERIFY(s.text.has_value());
    QCOMPARE(s.text->text, QStringLiteral("ok"));
    QVERIFY(!s.regularShape.has_value());
}

QTEST_MAIN(TestOlStyleLayerAndSources)
#include "test_ol_style_layer_and_sources.moc"
