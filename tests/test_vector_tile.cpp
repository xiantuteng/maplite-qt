#include "maplite/format/GlyphFormat.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/geom/Geometry.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/VectorTileSource.h"
#include "maplite/source/XYZTileSource.h"
#include "maplite/style/MapboxStyle.h"

#include <QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using namespace maplite;
using namespace maplite::format;

class TestVectorTile : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void mvtRoundTripPointLinePolygon();
    void mvtGzipRoundTrip();
    void vectorTileFromOfflineDirectory();
    void glyphPbfRoundTripAndRasterize();
    void osmVectorPresetAndQueryParamPbf();
    void mapboxStyleParseRenderAndLabelPriority();
    void mapboxStyleRegressionFixes();
};

void TestVectorTile::initTestCase()
{
    maplite::qt::registerMetaTypes();
}

namespace {

MvtTile makeSampleTile()
{
    MvtTile tile;
    MvtLayer layer;
    layer.name = QStringLiteral("demo");
    layer.extent = 4096;

    auto pt = std::make_shared<Feature>(
        QStringLiteral("1"),
        std::make_shared<geom::Point>(100, 200));
    pt->properties().insert(QStringLiteral("name"), QStringLiteral("poi"));
    pt->properties().insert(QStringLiteral("rank"), 3);
    pt->properties().insert(QStringLiteral("ok"), true);

    auto line = std::make_shared<Feature>(
        QStringLiteral("2"),
        std::make_shared<geom::LineString>(
            QVector<Coordinate>{Coordinate(0, 0), Coordinate(100, 50), Coordinate(200, 50)}));
    line->properties().insert(QStringLiteral("kind"), QStringLiteral("road"));

    QVector<Coordinate> ring = {
        Coordinate(10, 10), Coordinate(80, 10), Coordinate(80, 60), Coordinate(10, 60), Coordinate(10, 10)
    };
    QVector<Coordinate> hole = {
        Coordinate(30, 25), Coordinate(30, 45), Coordinate(50, 45), Coordinate(50, 25), Coordinate(30, 25)
    };
    auto poly = std::make_shared<Feature>(
        QStringLiteral("3"),
        std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring, hole}));
    poly->properties().insert(QStringLiteral("area"), 12.5);

    layer.features = {pt, line, poly};
    tile.layers = {layer};
    return tile;
}

} // namespace

void TestVectorTile::mvtRoundTripPointLinePolygon()
{
    MvtFormat fmt;
    const MvtTile original = makeSampleTile();
    const QByteArray bytes = fmt.writeTile(original, false);
    QVERIFY(!bytes.isEmpty());

    const MvtTile decoded = fmt.readTile(bytes);
    QCOMPARE(decoded.layers.size(), 1);
    QCOMPARE(decoded.layers[0].name, QStringLiteral("demo"));
    QCOMPARE(decoded.layers[0].features.size(), 3);

    const auto& f0 = decoded.layers[0].features[0];
    QVERIFY(f0->geometry());
    QCOMPARE(f0->geometry()->type(), GeometryType::Point);
    QCOMPARE(f0->property(QStringLiteral("name")).toString(), QStringLiteral("poi"));
    QCOMPARE(f0->property(QStringLiteral("ok")).toBool(), true);

    const auto& f1 = decoded.layers[0].features[1];
    QCOMPARE(f1->geometry()->type(), GeometryType::LineString);

    const auto& f2 = decoded.layers[0].features[2];
    QCOMPARE(f2->geometry()->type(), GeometryType::Polygon);
    const auto* poly = static_cast<geom::Polygon*>(f2->geometry().get());
    QVERIFY(poly->rings().size() >= 1);
}

void TestVectorTile::mvtGzipRoundTrip()
{
    MvtFormat fmt;
    const QByteArray gz = fmt.writeTile(makeSampleTile(), true);
    QVERIFY(gz.size() >= 2);
    QCOMPARE(static_cast<quint8>(gz[0]), 0x1f);
    QCOMPARE(static_cast<quint8>(gz[1]), 0x8b);

    const MvtTile decoded = fmt.readTile(gz);
    QCOMPARE(decoded.layers.size(), 1);
    QCOMPARE(decoded.layers[0].features.size(), 3);
}

void TestVectorTile::vectorTileFromOfflineDirectory()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    MvtFormat fmt;
    const QByteArray bytes = fmt.writeTile(makeSampleTile(), false);
    const QString path = tmp.path() + QStringLiteral("/2/1/0.mvt");
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(f.write(bytes), bytes.size());
    f.close();

    source::VectorTileSource src;
    src.setOfflineDirectory(tmp.path(), QStringLiteral("{z}/{x}/{y}.mvt"));
    QVERIFY(src.hasTile(TileCoord{2, 1, 0}));
    const MvtTile tile = src.getTile(TileCoord{2, 1, 0});
    QCOMPARE(tile.layers.size(), 1);
    QCOMPARE(tile.layers[0].features.size(), 3);
}

void TestVectorTile::glyphPbfRoundTripAndRasterize()
{
    Glyph g;
    g.id = static_cast<quint32>('A');
    g.width = 4;
    g.height = 4;
    g.left = -2;
    g.top = 12;
    g.advance = 14;
    const int bmpW = static_cast<int>(g.width) + 6;
    const int bmpH = static_cast<int>(g.height) + 6;
    g.bitmap = QByteArray(bmpW * bmpH, static_cast<char>(0));
    // Fill center pixels above the 0.75 (192) SDF outline threshold.
    for (int y = 3; y < 7; ++y) {
        for (int x = 3; x < 7; ++x) {
            g.bitmap[y * bmpW + x] = static_cast<char>(240);
        }
    }
    // Halo ring just below threshold.
    g.bitmap[2 * bmpW + 4] = static_cast<char>(175);

    FontStack stack;
    stack.name = QStringLiteral("Noto Sans Regular");
    stack.range = QStringLiteral("0-255");
    stack.glyphs.append(g);

    GlyphsPbf input;
    input.stacks.append(stack);

    GlyphFormat fmt;
    const QByteArray raw = fmt.writeGlyphs(input, false);
    const GlyphsPbf decoded = fmt.readGlyphs(raw);
    QCOMPARE(decoded.stacks.size(), 1);
    QCOMPARE(decoded.stacks[0].name, QStringLiteral("Noto Sans Regular"));
    QCOMPARE(decoded.stacks[0].range, QStringLiteral("0-255"));
    const Glyph* found = decoded.findGlyph(static_cast<quint32>('A'));
    QVERIFY(found != nullptr);
    QCOMPARE(found->width, 4u);
    QCOMPARE(found->height, 4u);
    QCOMPARE(found->left, -2);
    QCOMPARE(found->top, 12);
    QCOMPARE(found->advance, 14u);
    QVERIFY(found->hasBitmap());

    const QByteArray gz = fmt.writeGlyphs(input, true);
    QCOMPARE(static_cast<quint8>(gz[0]), 0x1f);
    QCOMPARE(static_cast<quint8>(gz[1]), 0x8b);
    const GlyphsPbf decodedGz = fmt.readGlyphs(gz);
    QVERIFY(decodedGz.findGlyph(static_cast<quint32>('A')) != nullptr);

    const QImage img = GlyphFormat::rasterizeSdfGlyph(
        *found, QColor(20, 40, 200), QColor(255, 255, 255));
    QCOMPARE(img.width(), bmpW);
    QCOMPARE(img.height(), bmpH);
    const QColor center = img.pixelColor(4, 4);
    QCOMPARE(center.alpha(), 255);
    QVERIFY(center.blue() > center.red());
    QCOMPARE(img.pixelColor(0, 0).alpha(), 0);
    QVERIFY(img.pixelColor(4, 2).alpha() > 0);
}

void TestVectorTile::osmVectorPresetAndQueryParamPbf()
{
    source::XYZTileSource src;
    src.setPreset(source::BaseMapPreset::OsmVector);
    QCOMPARE(src.urlTemplate(),
             QStringLiteral("https://vector.openstreetmap.org/shortbread_v1/{z}/{x}/{y}.mvt"));
    QVERIFY(src.cacheFilePath().contains(QStringLiteral("osm_shortbread_vector")));

    src.setPreset(source::BaseMapPreset::MapTilerVector);
    QCOMPARE(src.urlTemplate(),
             QStringLiteral("https://api.maptiler.com/tiles/v3/{z}/{x}/{y}.pbf?key={key}"));
    QVERIFY(src.cacheFilePath().contains(QStringLiteral("maptiler_vector")));
    src.setApiKey(QStringLiteral("demo-key"));
    QCOMPARE(src.apiKey(), QStringLiteral("demo-key"));

    src.setPreset(source::BaseMapPreset::MapTilerV4Vector);
    QCOMPARE(src.urlTemplate(),
             QStringLiteral("https://api.maptiler.com/tiles/v4/{z}/{x}/{y}?key={key}"));
    QVERIFY(src.cacheFilePath().contains(QStringLiteral("maptiler_v4_vector")));

    src.setUrlTemplate(QStringLiteral("https://api.maptiler.com/tiles/v3/{z}/{x}/{y}.pbf?key=demo"));
    QVERIFY(!src.offlineMode());
    QVERIFY(src.urlTemplate().contains(QStringLiteral("?key=demo")));
}

void TestVectorTile::mapboxStyleParseRenderAndLabelPriority()
{
    const QColor hsl = style::MapboxStyle::parseColor(QStringLiteral("hsl(60, 19%, 93%)"));
    QVERIFY(hsl.isValid());
    QVERIFY(hsl.red() > 230 && hsl.green() > 230 && hsl.blue() > 220);

    const QColor hsla = style::MapboxStyle::parseColor(QStringLiteral("hsla(205, 64%, 83%, 0.5)"));
    QVERIFY(hsla.isValid());
    QCOMPARE(hsla.alpha(), 128);

    const QByteArray styleJson = R"json({
        "version": 8,
        "name": "TestBaseV4",
        "layers": [
            {
                "id": "Background",
                "type": "background",
                "paint": { "background-color": "rgb(240, 240, 233)" }
            },
            {
                "id": "Water",
                "type": "fill",
                "source-layer": "water",
                "filter": ["==", ["geometry-type"], "Polygon"],
                "paint": { "fill-color": "rgb(100, 160, 220)" }
            },
            {
                "id": "Road",
                "type": "line",
                "source-layer": "road",
                "minzoom": 5,
                "paint": {
                    "line-color": "rgb(198, 199, 200)",
                    "line-width": ["interpolate", ["linear"], ["zoom"], 6, 2, 12, 8]
                }
            },
            {
                "id": "Place labels",
                "type": "symbol",
                "source-layer": "place_label",
                "minzoom": 8,
                "layout": {
                    "text-field": ["coalesce", ["get", "name:zh"], ["get", "name"]],
                    "text-size": 12
                },
                "paint": { "text-color": "rgb(60, 60, 60)" }
            },
            {
                "id": "City labels",
                "type": "symbol",
                "source-layer": "city_label",
                "minzoom": 4,
                "layout": {
                    "text-field": ["coalesce", ["get", "name:zh"], ["get", "name"]],
                    "text-size": ["interpolate", ["linear"], ["zoom"], 4, 14, 12, 20]
                },
                "paint": { "text-color": "rgb(0, 0, 0)" }
            }
        ]
    })json";

    QString err;
    auto parsed = style::MapboxStyle::fromJson(styleJson, &err);
    QVERIFY2(parsed != nullptr, qPrintable(err));
    QCOMPARE(parsed->layers().size(), 5);

    MvtTile tile;
    MvtLayer waterLayer;
    waterLayer.name = QStringLiteral("water");
    waterLayer.extent = 256;
    auto waterPoly = std::make_shared<Feature>();
    QVector<Coordinate> ring = {{0, 0}, {128, 0}, {128, 128}, {0, 128}, {0, 0}};
    waterPoly->setGeometry(std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring}));
    waterLayer.features.append(waterPoly);
    tile.layers.append(waterLayer);

    // Unstyled POI layer must NOT draw random dark dots.
    MvtLayer poiLayer;
    poiLayer.name = QStringLiteral("poi_noise");
    poiLayer.extent = 256;
    auto poiPt = std::make_shared<Feature>();
    poiPt->setGeometry(std::make_shared<geom::Point>(Coordinate(200, 200)));
    poiPt->properties().insert(QStringLiteral("name"), QStringLiteral("ShouldBeHidden"));
    poiLayer.features.append(poiPt);
    tile.layers.append(poiLayer);

    MvtLayer placeLayer;
    placeLayer.name = QStringLiteral("place_label");
    placeLayer.extent = 256;
    auto placePt = std::make_shared<Feature>();
    placePt->setGeometry(std::make_shared<geom::Point>(Coordinate(50, 50)));
    placePt->properties().insert(QStringLiteral("name"), QStringLiteral("SubDistrict"));
    placeLayer.features.append(placePt);
    tile.layers.append(placeLayer);

    MvtLayer cityLayer;
    cityLayer.name = QStringLiteral("city_label");
    cityLayer.extent = 256;
    auto cityPt = std::make_shared<Feature>();
    cityPt->setGeometry(std::make_shared<geom::Point>(Coordinate(100, 100)));
    cityPt->properties().insert(QStringLiteral("name:zh"), QStringLiteral("北京"));
    cityPt->properties().insert(QStringLiteral("name"), QStringLiteral("Beijing"));
    cityLayer.features.append(cityPt);
    tile.layers.append(cityLayer);

    const QImage rendered = parsed->renderTile(tile, 10, 256, 1.0, false);
    QCOMPARE(rendered.pixelColor(64, 64), QColor(100, 160, 220));
    // Unstyled POI point at (200, 200) must remain pure background color.
    QCOMPARE(rendered.pixelColor(200, 200), QColor(240, 240, 233));

    const QVector<style::StyledLabel> labels = parsed->extractLabels(tile, 10);
    QCOMPARE(labels.size(), 2);
    // City label (higher layer index) must come first with localized name and larger font size.
    QCOMPARE(labels[0].text, QStringLiteral("北京"));
    QCOMPARE(labels[1].text, QStringLiteral("SubDistrict"));
    QVERIFY(labels[0].fontSize > labels[1].fontSize);
    QVERIFY(labels[0].layerOrder > labels[1].layerOrder);
}

void TestVectorTile::mapboxStyleRegressionFixes()
{
    // P1 #5: 非法版本、缺失版本和空/无效图层必须被拒绝。
    QString err;
    QVERIFY(style::MapboxStyle::fromJson(R"({"version":7,"layers":[{"id":"bg","type":"background"}]})", &err) == nullptr);
    QVERIFY(style::MapboxStyle::fromJson(R"({"layers":[{"id":"bg","type":"background"}]})", &err) == nullptr);
    QVERIFY(style::MapboxStyle::fromJson(R"({"version":8,"layers":[null,{}]})", &err) == nullptr);

    // P1 #1: setStyleJson() 必须清除旧的 styleUrlTemplate_，防止离线恢复后覆盖手动样式。
    {
        source::XYZTileSource src;
        src.setOfflineMode(true);
        src.setStyleUrl(QStringLiteral("https://example.com/old-style.json"));
        QVERIFY(!src.styleUrl().isEmpty());
        QVERIFY(src.setStyleJson(R"({"version":8,"layers":[{"id":"bg","type":"background"}]})", &err));
        QVERIFY(src.styleUrl().isEmpty());
    }

    // P2 #6: 字符串 "1" 不得等于数字 1。
    Feature f;
    f.properties().insert(QStringLiteral("code"), QStringLiteral("1"));
    f.properties().insert(QStringLiteral("class"), QStringLiteral("road"));
    f.properties().insert(QStringLiteral("empty"), QStringLiteral(""));
    f.properties().insert(QStringLiteral("kind"), QStringLiteral("park"));

    const QJsonValue matchExpr = QJsonDocument::fromJson(
        R"(["match", ["get", "code"], 1, "num", "1", "str", "other"])").array();
    QCOMPARE(style::MapboxStyle::evaluateExpression(matchExpr, 10.0, &f).toString(),
             QStringLiteral("str"));

    // P2 #7: coalesce 必须保留空字符串，仅跳过 null/undefined。
    const QJsonValue coalesceExpr = QJsonDocument::fromJson(
        R"(["coalesce", ["get", "missing"], ["get", "empty"], "fallback"])").array();
    const QVariant cv = style::MapboxStyle::evaluateExpression(coalesceExpr, 10.0, &f);
    QVERIFY(cv.isValid() && !cv.isNull());
    QCOMPARE(cv.toString(), QStringLiteral(""));

    // P2 #8: GL v8 过滤器 ["==", "road", ["get", "class"]] 必须正确匹配。
    const QJsonValue glFilter = QJsonDocument::fromJson(
        R"(["==", "road", ["get", "class"]])").array();
    QVERIFY(style::MapboxStyle::matchesFilter(glFilter, 10.0, f));

    // P2 #9: categorical stops 字符串匹配与 default。
    const QJsonValue catStops = QJsonDocument::fromJson(
        R"({"property":"kind","type":"categorical","stops":[["park","#00ff00"]],"default":"#000000"})").object();
    QCOMPARE(style::MapboxStyle::evaluateExpression(catStops, 10.0, &f).toString(),
             QStringLiteral("#00ff00"));

    // P2 #11, #12, #14, #15, #19: Polygon line 描边、线标签、默认无光晕、先排序后截断、半透明背景合成。
    const QByteArray styleJson = R"json({
        "version": 8,
        "layers": [
            { "id": "bg1", "type": "background", "paint": { "background-color": "rgb(255, 0, 0)" } },
            { "id": "bg2", "type": "background", "paint": { "background-color": "rgb(0, 0, 255)", "background-opacity": 0.5 } },
            {
                "id": "poly-outline",
                "type": "line",
                "source-layer": "water",
                "paint": { "line-color": "rgb(0, 255, 0)", "line-width": 4, "line-dasharray": ["literal", [2, 1]] }
            },
            {
                "id": "road-labels",
                "type": "symbol",
                "source-layer": "roads",
                "minzoom": 10,
                "maxzoom": 14,
                "layout": { "text-field": "{name}", "text-size": 11 }
            },
            {
                "id": "places",
                "type": "symbol",
                "source-layer": "places",
                "layout": { "text-field": "{name}", "symbol-sort-key": ["get", "rank"] }
            }
        ]
    })json";
    auto s = style::MapboxStyle::fromJson(styleJson, &err);
    QVERIFY2(s != nullptr, qPrintable(err));

    MvtTile tile;
    MvtLayer water;
    water.name = QStringLiteral("water");
    water.extent = 256;
    auto poly = std::make_shared<Feature>();
    poly->setGeometry(std::make_shared<geom::Polygon>(
        QVector<QVector<Coordinate>>{{{32, 32}, {224, 32}, {224, 224}, {32, 224}, {32, 32}}}));
    water.features.append(poly);
    tile.layers.append(water);

    MvtLayer roads;
    roads.name = QStringLiteral("roads");
    roads.extent = 256;
    auto road = std::make_shared<Feature>();
    road->setGeometry(std::make_shared<geom::LineString>(QVector<Coordinate>{{10, 10}, {100, 100}}));
    road->properties().insert(QStringLiteral("name"), QStringLiteral("长安街"));
    roads.features.append(road);
    tile.layers.append(roads);

    MvtLayer places;
    places.name = QStringLiteral("places");
    places.extent = 256;
    for (int i = 0; i < 200; ++i) {
        auto p = std::make_shared<Feature>();
        p->setGeometry(std::make_shared<geom::Point>(Coordinate(i, i)));
        p->properties().insert(QStringLiteral("name"),
                               i == 185 ? QStringLiteral("TopCity") : QStringLiteral("P%1").arg(i));
        p->properties().insert(QStringLiteral("rank"), i == 185 ? 1 : 100 + i);
        places.features.append(p);
    }
    tile.layers.append(places);

    // P2 #19: 半透明蓝色背景叠在红色上，中心像素应混合为紫色而非纯蓝。
    const QImage img = s->renderTile(tile, 10, 256, 1.0, false);
    const QColor center = img.pixelColor(128, 128);
    QVERIFY(center.red() > 80 && center.blue() > 80);

    // P2 #10, #11: line 图层能为 Polygon 画出虚线绿色边框（["literal", [2, 1]]，线宽 4 -> 实线 8px / 间隔 4px）。
    const QColor onDash = img.pixelColor(35, 32);
    const QColor inGap = img.pixelColor(42, 32);
    QVERIFY(onDash.green() > 200);
    QVERIFY(inGap.green() < 80);

    // P2 #12, #14, #15: zoom=10 含 minzoom=10 的 road-labels（两点线几何中点应为 (55, 55)）；
    // 默认光晕为 0 透明；rank=1 的 TopCity 排在首位。
    const QVector<style::StyledLabel> labelsZ10 = s->extractLabels(tile, 10, QStringLiteral("zh"), 50);
    QCOMPARE(labelsZ10.size(), 50);
    QCOMPARE(labelsZ10[0].text, QStringLiteral("TopCity"));
    QCOMPARE(labelsZ10[0].haloWidth, 0.0);
    QCOMPARE(labelsZ10[0].haloColor.alpha(), 0);
    const QVector<style::StyledLabel> labelsAll = s->extractLabels(tile, 10, QStringLiteral("zh"), 250);
    bool foundMidpoint = false;
    for (const auto& l : labelsAll) {
        if (l.text == QStringLiteral("长安街")) {
            foundMidpoint = qFuzzyCompare(l.x, 55.0) && qFuzzyCompare(l.y, 55.0);
        }
    }
    QVERIFY(foundMidpoint);

    // maxzoom=14 为排他边界：zoom=14 时 road-labels 不应出现。
    const QVector<style::StyledLabel> labelsZ14 = s->extractLabels(tile, 14, QStringLiteral("zh"), 250);
    bool foundRoad = false;
    for (const auto& l : labelsZ14) {
        if (l.text == QStringLiteral("长安街")) {
            foundRoad = true;
        }
    }
    QVERIFY(!foundRoad);
}

QTEST_MAIN(TestVectorTile)
#include "test_vector_tile.moc"
