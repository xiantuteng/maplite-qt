#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/render/MapCamera.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/VectorSource.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QtTest>
#include <cmath>
#include <memory>

using namespace maplite;

namespace {

const QSize kSize(100, 100);

std::shared_ptr<layer::VectorLayer> addVectorLayer(Map& map, source::VectorSource& src,
                                                   const QString& id = QStringLiteral("v"),
                                                   int zIndex = 0)
{
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setId(id);
    layer->setSource(&src);
    layer->setZIndex(zIndex);
    map.addLayer(layer);
    return layer;
}

QImage renderMap(Map& map, const QSize& size = kSize)
{
    map.setViewportSize(size.width(), size.height());
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setResolution(1.0);
    map.view()->setPitch(0.0);
    map.view()->setRotation(0.0);
    render::MapCamera camera;
    camera.setViewportSize(size);
    camera.updateFromView(*map.view());
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    render::VectorStyleRenderer::paint(p, map, camera);
    p.end();
    return img;
}

QImage renderMapWithSampler(Map& map, const QSize& size, double pitchDeg, double resolution,
                            const render::ElevationSampler& sampler)
{
    map.setViewportSize(size.width(), size.height());
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setResolution(resolution);
    map.view()->setPitch(pitchDeg);
    map.view()->setRotation(0.0);
    render::MapCamera camera;
    camera.setViewportSize(size);
    camera.updateFromView(*map.view(), 0.0);
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    render::VectorStyleRenderer::paint(p, map, camera, sampler);
    p.end();
    return img;
}

QImage renderStyleWithSampler(const style::Style& style, const geom::Geometry& geometry,
                              const render::ElevationSampler& sampler, const QSize& size = kSize,
                              double pitchDeg = 45.0, double resolution = 10.0)
{
    Map map;
    source::VectorSource src;
    auto feature = std::make_shared<Feature>(QStringLiteral("f"), geometry.clone());
    feature->setStyle(style);
    src.addFeature(feature);
    addVectorLayer(map, src);
    return renderMapWithSampler(map, size, pitchDeg, resolution, sampler);
}

QImage renderStyle(const style::Style& style, const geom::Geometry& geometry)
{
    Map map;
    source::VectorSource src;
    auto feature = std::make_shared<Feature>(QStringLiteral("f"), geometry.clone());
    feature->setStyle(style);
    src.addFeature(feature);
    addVectorLayer(map, src);
    return renderMap(map);
}

int countPixels(const QImage& img, const QRect& rect, const std::function<bool(const QColor&)>& pred)
{
    int count = 0;
    const QRect r = rect.intersected(img.rect());
    for (int y = r.top(); y <= r.bottom(); ++y) {
        for (int x = r.left(); x <= r.right(); ++x) {
            if (pred(img.pixelColor(x, y))) {
                ++count;
            }
        }
    }
    return count;
}

style::Style symbolOnly()
{
    style::Style s;
    s.fill.reset();
    s.stroke.reset();
    return s;
}

} // namespace

class TestVectorStyleSymbols : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void regularShapeGeometry();
    void circleAndRegularShapeRender();
    void iconRenderAnchorTintAndScale();
    void iconLoadSources();
    void lineDashRender();
    void polygonFillHoleAndStroke();
    void patternFill();
    void textBackgroundAndAlongLine();
    void multiStyleOrderingAndOverride();
    void layerGroupOpacityVisibilityAndZIndex();
    void multiAndCircleGeometryRender();
    void geometryCollectionRender();
    void hitTestExpandsForExplicitSymbol();
    void terrainDrapeProjectsWithElevation();
    void terrainDrapePointLinePolygon();
    void terrainDrapePolygonWithHole();
    void terrainDrapeLargePolygonCoversInterior();
    void worldWrapRepeatsVectorFeatures();
};

void TestVectorStyleSymbols::initTestCase()
{
    qt::registerMetaTypes();
    render::VectorStyleRenderer::clearImageCache();
}

void TestVectorStyleSymbols::regularShapeGeometry()
{
    style::RegularShapeStyle s;
    s.shape = style::RegularShapeType::Square;
    s.radius = 10.f;
    QPolygonF poly = render::VectorStyleRenderer::regularShapePolygon(s);
    QCOMPARE(poly.size(), 4);
    QRectF bounds = poly.boundingRect();
    QVERIFY(std::abs(bounds.left() + 10.0) < 1e-6);
    QVERIFY(std::abs(bounds.right() - 10.0) < 1e-6);

    s.shape = style::RegularShapeType::Triangle;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 3);
    s.shape = style::RegularShapeType::Diamond;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 4);
    s.shape = style::RegularShapeType::Pentagon;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 5);
    s.shape = style::RegularShapeType::Hexagon;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 6);
    s.shape = style::RegularShapeType::Star;
    s.radius2 = 4.f;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 10);
    s.shape = style::RegularShapeType::Cross;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 12);
    s.shape = style::RegularShapeType::X;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 12);
    s.shape = style::RegularShapeType::Plus;
    QCOMPARE(render::VectorStyleRenderer::regularShapePolygon(s).size(), 12);
    s.shape = style::RegularShapeType::Circle;
    poly = render::VectorStyleRenderer::regularShapePolygon(s);
    QVERIFY(poly.size() >= 32);
    bounds = poly.boundingRect();
    QVERIFY(std::abs(bounds.width() - 20.0) < 0.5);

    // Generic polygon (points/radius/radius2/angle)
    style::RegularShapeStyle gen;
    gen.shape = style::RegularShapeType::Polygon;
    gen.points = 6;
    gen.radius = 10.f;
    gen.radius2 = 5.f;
    poly = render::VectorStyleRenderer::regularShapePolygon(gen);
    QCOMPARE(poly.size(), 6);
    QVERIFY(std::abs(poly.at(0).y() + 10.0) < 1e-6);
    QVERIFY(std::abs(std::hypot(poly.at(1).x(), poly.at(1).y()) - 5.0) < 1e-6);

    // rotation & scale & center translation
    s.shape = style::RegularShapeType::Square;
    s.radius = 10.f;
    s.scale = 2.f;
    poly = render::VectorStyleRenderer::regularShapePolygon(s, QPointF(3.0, 4.0));
    bounds = poly.boundingRect();
    QVERIFY(std::abs(bounds.center().x() - 3.0) < 1e-6);
    QVERIFY(std::abs(bounds.center().y() - 4.0) < 1e-6);
    QVERIFY(std::abs(bounds.width() - 40.0) < 1e-6);
    s.rotation = 0.25f * static_cast<float>(M_PI);
    poly = render::VectorStyleRenderer::regularShapePolygon(s);
    QVERIFY(poly.boundingRect().width() > 40.0);
}

void TestVectorStyleSymbols::circleAndRegularShapeRender()
{
    style::Style s = symbolOnly();
    style::CircleStyle c;
    c.radius = 10.f;
    c.fill = style::Fill{QColor(255, 0, 0, 255)};
    s.circle = c;
    QImage img = renderStyle(s, geom::Point(0.0, 0.0));
    QCOMPARE(img.pixelColor(50, 50), QColor(255, 0, 0, 255));
    QCOMPARE(img.pixelColor(58, 50), QColor(255, 0, 0, 255));
    QCOMPARE(qAlpha(img.pixel(62, 50)), 0);
    QCOMPARE(qAlpha(img.pixel(50, 38)), 0);

    c.opacity = 0.5f;
    s.circle = c;
    img = renderStyle(s, geom::Point(0.0, 0.0));
    const int a = qAlpha(img.pixel(50, 50));
    QVERIFY(a >= 120 && a <= 136);

    style::Style star = symbolOnly();
    style::RegularShapeStyle rs;
    rs.shape = style::RegularShapeType::Star;
    rs.radius = 12.f;
    rs.radius2 = 4.f;
    rs.fill = style::Fill{QColor(0, 200, 0, 255)};
    rs.stroke.color = QColor(0, 0, 0, 0);
    star.regularShape = rs;
    img = renderStyle(star, geom::Point(0.0, 0.0));
    QCOMPARE(img.pixelColor(50, 50), QColor(0, 200, 0, 255));
    // 星形顶部尖端存在抗锯齿覆盖率，绿色通道应显著且非透明。
    const QColor tip = img.pixelColor(50, 40);
    QVERIFY(tip.green() > 150 && tip.alpha() > 100 && tip.red() < 30);
    QCOMPARE(qAlpha(img.pixel(62, 38)), 0);

    // circle displacement
    style::Style disp = symbolOnly();
    style::CircleStyle dc;
    dc.radius = 4.f;
    dc.fill = style::Fill{QColor(0, 0, 255, 255)};
    dc.displacement = QPointF(15.0, -10.0);
    disp.circle = dc;
    img = renderStyle(disp, geom::Point(0.0, 0.0));
    QCOMPARE(img.pixelColor(65, 40), QColor(0, 0, 255, 255));
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);
}

void TestVectorStyleSymbols::iconRenderAnchorTintAndScale()
{
    QImage icon(10, 10, QImage::Format_ARGB32_Premultiplied);
    icon.fill(QColor(0, 180, 0, 255));

    style::Style s = symbolOnly();
    style::IconStyle ic;
    ic.image = icon;
    ic.anchor = QPointF(0.0, 0.0);
    ic.anchorXUnits = style::IconStyle::AnchorUnits::Pixels;
    ic.anchorYUnits = style::IconStyle::AnchorUnits::Pixels;
    ic.displacement = QPointF(5.0, 7.0);
    s.icon = ic;
    QImage img = renderStyle(s, geom::Point(0.0, 0.0));
    // Screen anchor at (50,50); top-left (55,57), covers 55..64 x 57..66.
    QCOMPARE(img.pixelColor(57, 59), QColor(0, 180, 0, 255));
    QCOMPARE(img.pixelColor(63, 65), QColor(0, 180, 0, 255));
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);
    QCOMPARE(qAlpha(img.pixel(66, 59)), 0);

    // color tint
    ic.color = QColor(255, 0, 0);
    s.icon = ic;
    img = renderStyle(s, geom::Point(0.0, 0.0));
    QCOMPARE(img.pixelColor(57, 59), QColor(255, 0, 0, 255));

    // center anchor + scale 2
    ic.color = QColor();
    ic.anchor = QPointF(0.5, 0.5);
    ic.anchorXUnits = style::IconStyle::AnchorUnits::Fraction;
    ic.anchorYUnits = style::IconStyle::AnchorUnits::Fraction;
    ic.displacement = QPointF(0.0, 0.0);
    ic.scale = 2.0f;
    s.icon = ic;
    img = renderStyle(s, geom::Point(0.0, 0.0));
    // 20x20 centered at (50,50) -> covers 40..59
    QCOMPARE(img.pixelColor(42, 42), QColor(0, 180, 0, 255));
    QCOMPARE(img.pixelColor(57, 57), QColor(0, 180, 0, 255));
    QCOMPARE(qAlpha(img.pixel(38, 50)), 0);

    // rotation 90 degrees around center: hidden anchor irrelevant for square; use opacity
    ic.scale = 1.0f;
    ic.opacity = 0.5f;
    s.icon = ic;
    img = renderStyle(s, geom::Point(0.0, 0.0));
    const int a = qAlpha(img.pixel(50, 50));
    QVERIFY(a >= 120 && a <= 136);
}

void TestVectorStyleSymbols::iconLoadSources()
{
    style::IconStyle ic;
    ic.src = QStringLiteral(MLQT_ASSETS_DIR "/vector/marker_pin.png");
    QImage img;
    QVERIFY(render::VectorStyleRenderer::loadIconImage(ic, &img));
    QCOMPARE(img.size(), QSize(64, 64));
    QVERIFY(render::VectorStyleRenderer::cachedImageCount() >= 1);

    // data URI
    QByteArray bytes;
    QBuffer buffer(&bytes);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QImage tiny(4, 3, QImage::Format_ARGB32);
    tiny.fill(Qt::blue);
    QVERIFY(tiny.save(&buffer, "PNG"));
    buffer.close();
    style::IconStyle dataIcon;
    dataIcon.src = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
    QVERIFY(render::VectorStyleRenderer::loadIconImage(dataIcon, &img));
    QCOMPARE(img.size(), QSize(4, 3));

    // tinted icon cached under distinct key
    dataIcon.color = QColor(Qt::red);
    QVERIFY(render::VectorStyleRenderer::loadIconImage(dataIcon, &img));
    QCOMPARE(img.pixelColor(1, 1), QColor(255, 0, 0, 255));

    style::IconStyle bad;
    bad.src = QStringLiteral("/nonexistent/does-not-exist.png");
    QVERIFY(!render::VectorStyleRenderer::loadIconImage(bad, &img));

    render::VectorStyleRenderer::clearImageCache();
    QCOMPARE(render::VectorStyleRenderer::cachedImageCount(), 0);
}

void TestVectorStyleSymbols::lineDashRender()
{
    style::Style s;
    s.fill.reset();
    style::Stroke st;
    st.color = QColor(0, 0, 255, 255);
    st.width = 4.0f;
    st.lineDash = {10.0f, 10.0f};
    st.lineCap = Qt::FlatCap;
    s.stroke = st;
    QVector<Coordinate> coords;
    coords << Coordinate(-30.0, 0.0) << Coordinate(30.0, 0.0);
    QImage img = renderStyle(s, geom::LineString(coords));
    // screen x 20..80; pattern 10 on / 10 off starting at x=20.
    QCOMPARE(img.pixelColor(25, 50), QColor(0, 0, 255, 255));
    QCOMPARE(img.pixelColor(45, 50), QColor(0, 0, 255, 255));
    QCOMPARE(qAlpha(img.pixel(55, 50)), 0);
    QCOMPARE(img.pixelColor(65, 50), QColor(0, 0, 255, 255));
    // line width 4 => y 48..52
    QCOMPARE(img.pixelColor(45, 49), QColor(0, 0, 255, 255));
    QCOMPARE(img.pixelColor(45, 51), QColor(0, 0, 255, 255));
    QCOMPARE(qAlpha(img.pixel(45, 45)), 0);

    // dash offset shifts the pattern
    st.lineDashOffset = 10.0f;
    s.stroke = st;
    img = renderStyle(s, geom::LineString(coords));
    QCOMPARE(qAlpha(img.pixel(25, 50)), 0);
    QCOMPARE(img.pixelColor(35, 50), QColor(0, 0, 255, 255));
}

void TestVectorStyleSymbols::polygonFillHoleAndStroke()
{
    QVector<Coordinate> outer;
    outer << Coordinate(-30.0, -30.0) << Coordinate(30.0, -30.0) << Coordinate(30.0, 30.0)
          << Coordinate(-30.0, 30.0) << Coordinate(-30.0, -30.0);
    QVector<Coordinate> hole;
    hole << Coordinate(-10.0, -10.0) << Coordinate(10.0, -10.0) << Coordinate(10.0, 10.0)
         << Coordinate(-10.0, 10.0) << Coordinate(-10.0, -10.0);
    geom::Polygon poly(QVector<QVector<Coordinate>>{outer, hole});

    style::Style s;
    s.fill = style::Fill{QColor(0, 255, 0, 255)};
    style::Stroke st;
    st.color = QColor(255, 0, 0, 255);
    st.width = 2.0f;
    st.lineJoin = Qt::MiterJoin;
    s.stroke = st;
    QImage img = renderStyle(s, poly);
    QCOMPARE(img.pixelColor(30, 50), QColor(0, 255, 0, 255));
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);
    // outer top edge at screen y=20, hole top edge at y=40
    const QColor edgeOuter = img.pixelColor(50, 20);
    QVERIFY(edgeOuter.red() > 200 && edgeOuter.green() < 80 && edgeOuter.alpha() > 200);
    const QColor edgeHole = img.pixelColor(50, 40);
    QVERIFY(edgeHole.red() > 200 && edgeHole.green() < 80 && edgeHole.alpha() > 200);
    QCOMPARE(qAlpha(img.pixel(5, 5)), 0);
}

void TestVectorStyleSymbols::patternFill()
{
    QImage pattern(4, 4, QImage::Format_ARGB32_Premultiplied);
    pattern.fill(QColor(30, 90, 200, 255));
    style::Style s;
    s.fill = style::Fill{QColor(255, 0, 0, 255)};
    s.fill->pattern = pattern;
    s.stroke.reset();
    QVector<Coordinate> ring;
    ring << Coordinate(-20.0, -20.0) << Coordinate(20.0, -20.0) << Coordinate(20.0, 20.0)
         << Coordinate(-20.0, 20.0) << Coordinate(-20.0, -20.0);
    QImage img = renderStyle(s, geom::Polygon(QVector<QVector<Coordinate>>{ring}));
    QCOMPARE(img.pixelColor(50, 50), QColor(30, 90, 200, 255));
    QCOMPARE(qAlpha(img.pixel(10, 10)), 0);
}

void TestVectorStyleSymbols::textBackgroundAndAlongLine()
{
    style::Style s = symbolOnly();
    style::TextStyle t;
    t.text = QStringLiteral("A");
    t.fontSize = 24.0f;
    t.bold = true;
    t.color = QColor(255, 0, 0, 255);
    t.backgroundFill = style::Fill{QColor(0, 255, 0, 255)};
    t.padding = QSizeF(8.0, 4.0);
    s.text = t;
    QImage img = renderStyle(s, geom::Point(0.0, 0.0));
    const int redPixels = countPixels(img, QRect(20, 20, 60, 60), [](const QColor& c) {
        return c.alpha() > 200 && c.red() > 200 && c.green() < 80;
    });
    const int greenPixels = countPixels(img, QRect(20, 20, 60, 60), [](const QColor& c) {
        return c.alpha() > 200 && c.green() > 200 && c.red() < 80;
    });
    QVERIFY(redPixels > 5);
    QVERIFY(greenPixels > 20);
    QCOMPARE(qAlpha(img.pixel(2, 2)), 0);

    // Text along line
    style::Style ls = symbolOnly();
    style::TextStyle lt;
    lt.text = QStringLiteral("HELLO");
    lt.fontSize = 14.0f;
    lt.bold = true;
    lt.fill = style::Fill{QColor(0, 0, 0, 255)};
    lt.placement = style::TextPlacement::LineString;
    ls.text = lt;
    QVector<Coordinate> coords;
    coords << Coordinate(-40.0, 0.0) << Coordinate(40.0, 0.0);
    img = renderStyle(ls, geom::LineString(coords));
    const int textPixels = countPixels(img, QRect(10, 35, 80, 30), [](const QColor& c) {
        return c.alpha() > 100;
    });
    QVERIFY(textPixels > 10);
    const int offBand = countPixels(img, QRect(10, 0, 80, 20), [](const QColor& c) {
        return c.alpha() > 0;
    });
    QCOMPARE(offBand, 0);

    // Text centered on polygon extent
    style::Style ps = symbolOnly();
    style::TextStyle pt;
    pt.text = QStringLiteral("Park");
    pt.fontSize = 16.0f;
    pt.fill = style::Fill{QColor(10, 20, 30, 255)};
    ps.text = pt;
    QVector<Coordinate> ring;
    ring << Coordinate(-30.0, -20.0) << Coordinate(30.0, -20.0) << Coordinate(30.0, 20.0)
         << Coordinate(-30.0, 20.0) << Coordinate(-30.0, -20.0);
    img = renderStyle(ps, geom::Polygon(QVector<QVector<Coordinate>>{ring}));
    const int polyText = countPixels(img, QRect(20, 35, 60, 30), [](const QColor& c) {
        return c.alpha() > 100;
    });
    QVERIFY(polyText > 10);
}

void TestVectorStyleSymbols::multiStyleOrderingAndOverride()
{
    Map map;
    source::VectorSource src;
    auto feature = std::make_shared<Feature>(QStringLiteral("pt"), std::make_shared<geom::Point>(0.0, 0.0));
    src.addFeature(feature);
    auto vl = addVectorLayer(map, src);
    vl->setMultiStyleFunction([](const Feature&, double) {
        style::StyleList list;
        style::Style big = symbolOnly();
        style::CircleStyle c1;
        c1.radius = 12.f;
        c1.fill = style::Fill{QColor(255, 0, 0, 255)};
        big.circle = c1;
        list.append(big);
        style::Style small = symbolOnly();
        style::CircleStyle c2;
        c2.radius = 5.f;
        c2.fill = style::Fill{QColor(0, 0, 255, 255)};
        small.circle = c2;
        list.append(small);
        return list;
    });
    QImage img = renderMap(map);
    // later style drawn on top
    QCOMPARE(img.pixelColor(50, 50), QColor(0, 0, 255, 255));
    QCOMPARE(img.pixelColor(59, 50), QColor(255, 0, 0, 255));

    QCOMPARE(vl->resolveStyles(*feature, 1.0).size(), 2);

    // feature-level style list overrides layer function
    style::Style green = symbolOnly();
    style::CircleStyle cg;
    cg.radius = 12.f;
    cg.fill = style::Fill{QColor(0, 200, 0, 255)};
    green.circle = cg;
    feature->setStyles({green});
    img = renderMap(map);
    QCOMPARE(img.pixelColor(50, 50), QColor(0, 200, 0, 255));
    QCOMPARE(img.pixelColor(59, 50), QColor(0, 200, 0, 255));

    // empty style list means nothing drawn
    feature->setStyles({});
    img = renderMap(map);
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);

    // legacy single style override still wins
    feature->clearStyles();
    style::Style legacy = symbolOnly();
    style::CircleStyle cl;
    cl.radius = 6.f;
    cl.fill = style::Fill{QColor(255, 255, 0, 255)};
    legacy.circle = cl;
    feature->setStyle(legacy);
    img = renderMap(map);
    QCOMPARE(img.pixelColor(50, 50), QColor(255, 255, 0, 255));

    // zIndex ordering inside style list
    feature->clearStyle();
    vl->setMultiStyleFunction([](const Feature&, double) {
        style::StyleList list;
        style::Style first = symbolOnly();
        style::CircleStyle c;
        c.radius = 10.f;
        c.fill = style::Fill{QColor(255, 0, 0, 255)};
        first.circle = c;
        first.zIndex = 10.f;
        list.append(first);
        style::Style second = symbolOnly();
        second.circle = c;
        second.circle->fill = style::Fill{QColor(0, 0, 255, 255)};
        second.zIndex = 1.f;
        list.append(second);
        return list;
    });
    img = renderMap(map);
    // zIndex 1 (blue) drawn first, zIndex 10 (red) drawn on top
    QCOMPARE(img.pixelColor(50, 50), QColor(255, 0, 0, 255));
}

void TestVectorStyleSymbols::layerGroupOpacityVisibilityAndZIndex()
{
    Map map;
    source::VectorSource src;
    style::Style red = symbolOnly();
    style::CircleStyle c;
    c.radius = 8.f;
    c.fill = style::Fill{QColor(255, 0, 0, 255)};
    red.circle = c;
    auto feature = std::make_shared<Feature>(QStringLiteral("pt"), std::make_shared<geom::Point>(0.0, 0.0));
    feature->setStyle(red);
    src.addFeature(feature);

    auto group = std::make_shared<layer::LayerGroup>();
    group->setId(QStringLiteral("group"));
    group->setOpacity(0.5);
    auto vl = std::make_shared<layer::VectorLayer>();
    vl->setId(QStringLiteral("child"));
    vl->setSource(&src);
    group->addLayer(vl);
    map.addLayer(group);

    QImage img = renderMap(map);
    const int a = qAlpha(img.pixel(50, 50));
    QVERIFY(a >= 120 && a <= 136);
    QVERIFY(img.pixelColor(50, 50).red() > 240);

    group->setVisible(false);
    img = renderMap(map);
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);

    group->setVisible(true);
    vl->setVisible(false);
    img = renderMap(map);
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);
    vl->setVisible(true);
    group->setOpacity(1.0);

    // zIndex: higher zIndex on top regardless of add order
    Map map2;
    source::VectorSource lowSrc;
    source::VectorSource highSrc;
    style::Style blue = symbolOnly();
    blue.circle = c;
    blue.circle->fill = style::Fill{QColor(0, 0, 255, 255)};
    auto lowFeature = std::make_shared<Feature>(QStringLiteral("low"), std::make_shared<geom::Point>(0.0, 0.0));
    lowFeature->setStyle(red);
    auto highFeature = std::make_shared<Feature>(QStringLiteral("high"), std::make_shared<geom::Point>(0.0, 0.0));
    highFeature->setStyle(blue);
    lowSrc.addFeature(lowFeature);
    highSrc.addFeature(highFeature);
    auto highLayer = addVectorLayer(map2, highSrc, QStringLiteral("high"), 20);
    auto lowLayer = addVectorLayer(map2, lowSrc, QStringLiteral("low"), 5);
    img = renderMap(map2);
    QCOMPARE(img.pixelColor(50, 50), QColor(0, 0, 255, 255));
    lowLayer->setZIndex(30);
    img = renderMap(map2);
    QCOMPARE(img.pixelColor(50, 50), QColor(255, 0, 0, 255));

    // zoom range filter
    lowLayer->setMinZoom(100.0);
    img = renderMap(map2);
    QCOMPARE(img.pixelColor(50, 50), QColor(0, 0, 255, 255));
    highLayer->setMinZoom(100.0);
    img = renderMap(map2);
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);
}

void TestVectorStyleSymbols::multiAndCircleGeometryRender()
{
    style::Style s = symbolOnly();
    style::CircleStyle c;
    c.radius = 4.f;
    c.fill = style::Fill{QColor(0, 0, 255, 255)};
    s.circle = c;
    QVector<Coordinate> pts;
    pts << Coordinate(-20.0, 0.0) << Coordinate(20.0, 0.0);
    QImage img = renderStyle(s, geom::MultiPoint(pts));
    QCOMPARE(img.pixelColor(30, 50), QColor(0, 0, 255, 255));
    QCOMPARE(img.pixelColor(70, 50), QColor(0, 0, 255, 255));
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);

    style::Style line = symbolOnly();
    style::Stroke st;
    st.color = QColor(0, 255, 0, 255);
    st.width = 2.0f;
    line.stroke = st;
    QVector<QVector<Coordinate>> lines;
    lines << (QVector<Coordinate>{Coordinate(-30.0, -15.0), Coordinate(30.0, -15.0)})
          << (QVector<Coordinate>{Coordinate(-30.0, 15.0), Coordinate(30.0, 15.0)});
    img = renderStyle(line, geom::MultiLineString(lines));
    QVERIFY(img.pixelColor(50, 35).green() > 200);
    QVERIFY(img.pixelColor(50, 65).green() > 200);
    QCOMPARE(qAlpha(img.pixel(50, 50)), 0);

    style::Style area;
    area.fill = style::Fill{QColor(255, 200, 0, 255)};
    area.stroke.reset();
    QVector<Coordinate> ring;
    ring << Coordinate(-25.0, -25.0) << Coordinate(-5.0, -25.0) << Coordinate(-5.0, -5.0)
         << Coordinate(-25.0, -5.0) << Coordinate(-25.0, -25.0);
    QVector<QVector<Coordinate>> rings = {ring};
    img = renderStyle(area, geom::MultiPolygon(QVector<QVector<QVector<Coordinate>>>{rings}));
    QCOMPARE(img.pixelColor(30, 65), QColor(255, 200, 0, 255));
    QCOMPARE(qAlpha(img.pixel(80, 80)), 0);

    style::Style circle = symbolOnly();
    circle.fill = style::Fill{QColor(255, 0, 255, 255)};
    img = renderStyle(circle, geom::Circle(Coordinate(0.0, 0.0), 12.0));
    QCOMPARE(img.pixelColor(50, 50), QColor(255, 0, 255, 255));
    QCOMPARE(img.pixelColor(60, 50), QColor(255, 0, 255, 255));
    QCOMPARE(qAlpha(img.pixel(66, 50)), 0);
}

void TestVectorStyleSymbols::geometryCollectionRender()
{
    QVector<std::shared_ptr<geom::Geometry>> children;
    children << std::make_shared<geom::Point>(Coordinate(-20.0, 0.0));
    QVector<Coordinate> line;
    line << Coordinate(10.0, -15.0) << Coordinate(10.0, 15.0);
    children << std::make_shared<geom::LineString>(line);
    geom::GeometryCollection gc(children);

    Map map;
    source::VectorSource src;
    auto feature = std::make_shared<Feature>(QStringLiteral("gc"), gc.clone());
    style::Style s = symbolOnly();
    style::CircleStyle c;
    c.radius = 4.f;
    c.fill = style::Fill{QColor(255, 128, 0, 255)};
    s.circle = c;
    style::Stroke st;
    st.color = QColor(0, 128, 255, 255);
    st.width = 2.0f;
    s.stroke = st;
    feature->setStyle(s);
    src.addFeature(feature);
    addVectorLayer(map, src);
    const QImage img = renderMap(map);
    QCOMPARE(img.pixelColor(30, 50), QColor(255, 128, 0, 255));
    QVERIFY(img.pixelColor(60, 50).blue() > 180);
}

void TestVectorStyleSymbols::hitTestExpandsForExplicitSymbol()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setResolution(1.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(QStringLiteral("pt"), std::make_shared<geom::Point>(0.0, 0.0)));
    auto vl = addVectorLayer(map, src);

    const QPointF center = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    const QPointF near = map.getPixelFromCoordinate(Coordinate(8.0, 0.0));
    // Default style has no explicit symbol: only explicit tolerance applies.
    QVERIFY(!map.hasFeatureAtPixel(near, 2.0));

    style::Style s = symbolOnly();
    style::CircleStyle c;
    c.radius = 12.f;
    c.fill = style::Fill{QColor(255, 0, 0, 255)};
    s.circle = c;
    vl->setStyle(s);
    QVERIFY(map.hasFeatureAtPixel(center, 2.0));
    QVERIFY(map.hasFeatureAtPixel(near, 2.0));
    const QPointF far = map.getPixelFromCoordinate(Coordinate(20.0, 0.0));
    QVERIFY(!map.hasFeatureAtPixel(far, 2.0));
}

void TestVectorStyleSymbols::terrainDrapeProjectsWithElevation()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setResolution(10.0);
    map.view()->setPitch(45.0);
    render::MapCamera camera;
    camera.setViewportSize(QSize(200, 200));
    camera.updateFromView(*map.view(), 0.0);

    QPointF flat;
    QPointF raised;
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      camera.viewProjection(), QSize(200, 200),
                                                      &flat));
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      camera.viewProjection(), QSize(200, 200),
                                                      &raised, 100.0));
    QVERIFY(std::abs(flat.x() - 100.0) < 1e-3);
    QVERIFY(std::abs(flat.y() - 100.0) < 1e-3);
    QVERIFY(std::hypot(raised.x() - flat.x(), raised.y() - flat.y()) > 5.0);

    // 俯视（无倾角）时 z 不影响屏幕坐标
    map.view()->setPitch(0.0);
    camera.updateFromView(*map.view(), 0.0);
    QPointF orthoFlat;
    QPointF orthoRaised;
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      camera.viewProjection(), QSize(200, 200),
                                                      &orthoFlat, 0.0));
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      camera.viewProjection(), QSize(200, 200),
                                                      &orthoRaised, 500.0));
    QVERIFY(std::hypot(orthoRaised.x() - orthoFlat.x(), orthoRaised.y() - orthoFlat.y()) < 1e-3);
}

void TestVectorStyleSymbols::terrainDrapePointLinePolygon()
{
    const QSize size(200, 200);
    const double res = 10.0;
    const double pitch = 45.0;

    // 点符号：按高程抬升
    Map pointMap;
    source::VectorSource pointSrc;
    auto pointFeature = std::make_shared<Feature>(QStringLiteral("p"),
                                                  std::make_shared<geom::Point>(0.0, 0.0));
    style::Style pointStyle = symbolOnly();
    style::CircleStyle pc;
    pc.radius = 5.f;
    pc.fill = style::Fill{QColor(255, 0, 0, 255)};
    pointStyle.circle = pc;
    pointFeature->setStyle(pointStyle);
    pointSrc.addFeature(pointFeature);
    addVectorLayer(pointMap, pointSrc);
    int pointCalls = 0;
    auto pointSampler = [&](const Coordinate& c, double* z) {
        Q_UNUSED(c);
        ++pointCalls;
        *z = 100.0;
        return true;
    };
    QImage img = renderMapWithSampler(pointMap, size, pitch, res, pointSampler);
    render::MapCamera cam;
    cam.setViewportSize(size);
    cam.updateFromView(*pointMap.view(), 0.0);
    QPointF flat;
    QPointF raised;
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      cam.viewProjection(), size, &flat, 0.0));
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      cam.viewProjection(), size, &raised, 100.0));
    QVERIFY(pointCalls > 0);
    QVERIFY(std::hypot(raised.x() - flat.x(), raised.y() - flat.y()) > 5.0);
    QVERIFY(img.pixelColor(qRound(raised.x()), qRound(raised.y())).red() > 200);
    QCOMPARE(qAlpha(img.pixel(qRound(flat.x()), qRound(flat.y()))), 0);

    // 采样失败时回退平面 z=0
    auto failSampler = [](const Coordinate&, double*) { return false; };
    img = renderMapWithSampler(pointMap, size, pitch, res, failSampler);
    QVERIFY(img.pixelColor(qRound(flat.x()), qRound(flat.y())).red() > 200);
    QCOMPARE(qAlpha(img.pixel(qRound(raised.x()), qRound(raised.y()))), 0);

    // 线：长线段细分采样并贴地
    int lineCalls = 0;
    auto lineSampler = [&](const Coordinate&, double* z) {
        ++lineCalls;
        *z = 100.0;
        return true;
    };
    style::Style lineStyle;
    lineStyle.fill.reset();
    style::Stroke ls;
    ls.color = QColor(0, 0, 255, 255);
    ls.width = 3.0f;
    ls.lineCap = Qt::FlatCap;
    lineStyle.stroke = ls;
    QVector<Coordinate> lineCoords;
    lineCoords << Coordinate(-400.0, 0.0) << Coordinate(400.0, 0.0);
    img = renderStyleWithSampler(lineStyle, geom::LineString(lineCoords), lineSampler, size,
                                 pitch, res);
    // 单段线长 800，步长 res*8=80 => 应采样 11 个点
    QVERIFY(lineCalls >= 10);
    QVERIFY(img.pixelColor(qRound(raised.x()), qRound(raised.y())).blue() > 200);
    QCOMPARE(qAlpha(img.pixel(qRound(flat.x()), qRound(flat.y()))), 0);

    // 面：内部地形起伏由贴地三角网跟随（边界保持 z=0）
    auto bumpSampler = [](const Coordinate& c, double* z) {
        *z = (std::abs(c.y) < 30.0 && std::abs(c.x) < 200.0) ? 200.0 : 0.0;
        return true;
    };
    style::Style polyStyle;
    polyStyle.fill = style::Fill{QColor(0, 180, 0, 255)};
    polyStyle.stroke.reset();
    QVector<Coordinate> ring;
    ring << Coordinate(-600.0, -50.0) << Coordinate(600.0, -50.0) << Coordinate(600.0, 50.0)
         << Coordinate(-600.0, 50.0) << Coordinate(-600.0, -50.0);
    img = renderStyleWithSampler(polyStyle, geom::Polygon(QVector<QVector<Coordinate>>{ring}),
                                 bumpSampler, size, pitch, res);
    QPointF bumpPoint;
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      cam.viewProjection(), size, &bumpPoint, 200.0));
    QVERIFY(std::hypot(bumpPoint.x() - flat.x(), bumpPoint.y() - flat.y()) > 10.0);
    const QColor bumpColor = img.pixelColor(qRound(bumpPoint.x()), qRound(bumpPoint.y()));
    QVERIFY2(bumpColor.green() > 150 && bumpColor.alpha() > 200,
             qPrintable(QStringLiteral("bump pixel %1").arg(bumpColor.name())));
}

void TestVectorStyleSymbols::terrainDrapePolygonWithHole()
{
    const QSize size(200, 200);
    QVector<Coordinate> outer;
    outer << Coordinate(-300.0, -300.0) << Coordinate(300.0, -300.0) << Coordinate(300.0, 300.0)
          << Coordinate(-300.0, 300.0) << Coordinate(-300.0, -300.0);
    QVector<Coordinate> hole;
    hole << Coordinate(-100.0, -100.0) << Coordinate(100.0, -100.0) << Coordinate(100.0, 100.0)
         << Coordinate(-100.0, 100.0) << Coordinate(-100.0, -100.0);
    style::Style style;
    style.fill = style::Fill{QColor(0, 200, 0, 255)};
    style.stroke.reset();
    auto sampler = [](const Coordinate&, double* z) {
        *z = 100.0;
        return true;
    };
    const QImage img = renderStyleWithSampler(style, geom::Polygon(QVector<QVector<Coordinate>>{outer, hole}),
                                             sampler, size, 45.0, 10.0);
    Map map;
    map.setViewportSize(size.width(), size.height());
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setResolution(10.0);
    map.view()->setPitch(45.0);
    render::MapCamera cam;
    cam.setViewportSize(size);
    cam.updateFromView(*map.view(), 0.0);
    QPointF ringPoint;
    QPointF holePoint;
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(200.0, 0.0), Coordinate(0.0, 0.0),
                                                      cam.viewProjection(), size, &ringPoint, 100.0));
    QVERIFY(render::VectorStyleRenderer::projectPoint(Coordinate(0.0, 0.0), Coordinate(0.0, 0.0),
                                                      cam.viewProjection(), size, &holePoint, 100.0));
    QVERIFY(img.pixelColor(qRound(ringPoint.x()), qRound(ringPoint.y())).green() > 150);
    QCOMPARE(qAlpha(img.pixel(qRound(holePoint.x()), qRound(holePoint.y()))), 0);
}

void TestVectorStyleSymbols::worldWrapRepeatsVectorFeatures()
{
    const QSize size(900, 100);
    const double worldWidth = 2.0 * proj::kHalfWorld3857;

    Map map;
    source::VectorSource src;
    auto feature = std::make_shared<Feature>(
        QStringLiteral("f"), std::make_shared<geom::Point>(0.0, 0.0));
    style::Style s = symbolOnly();
    style::CircleStyle c;
    c.radius = 5.0f;
    c.fill = style::Fill{QColor(255, 0, 0, 255)};
    s.circle = c;
    feature->setStyle(s);
    src.addFeature(feature);
    addVectorLayer(map, src);

    map.setViewportSize(size.width(), size.height());
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setResolution(worldWidth / 100.0);
    map.view()->setPitch(0.0);
    map.view()->setRotation(0.0);
    render::MapCamera camera;
    camera.setViewportSize(size);
    camera.updateFromView(*map.view());
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    render::VectorStyleRenderer::paint(p, map, camera);
    p.end();

    // minZoom=0 时 zoom 0 对应世界宽度 256 像素；相邻副本水平偏移 256 像素。
    const double worldPixelWidth = worldWidth / map.view()->resolution();
    const int centerX = 450;
    const int centerY = 50;
    const int offset = static_cast<int>(std::lround(worldPixelWidth));
    for (int x : {centerX - offset, centerX, centerX + offset}) {
        const QColor px = img.pixelColor(x, centerY);
        QVERIFY2(px.red() > 200 && px.green() < 60 && px.blue() < 60,
                 qPrintable(QStringLiteral("x=%1 color %2").arg(x).arg(px.name())));
    }

    // 循环命中也应命中重复世界副本上的要素。
    QVERIFY(map.hasFeatureAtPixel(QPointF(centerX - offset, centerY), 3.0));
    QVERIFY(map.hasFeatureAtPixel(QPointF(centerX + offset, centerY), 3.0));
    QVERIFY(!map.hasFeatureAtPixel(QPointF(centerX - offset / 2, centerY), 3.0));
}

void TestVectorStyleSymbols::terrainDrapeLargePolygonCoversInterior()
{
    source::AsciiGridTerrainSource terrain;
    QVERIFY(terrain.load(QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc")));
    QVERIFY(terrain.isValid());

    const QSize size(400, 300);
    const double res = 45.0;
    const Coordinate center = proj::fromLonLat(116.5, 39.5);
    QVector<Coordinate> ring;
    const int n = 120;
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * M_PI * i / n;
        const double rr = 5000.0 * (1.0 + 0.22 * std::sin(5.0 * a) + 0.06 * std::sin(13.0 * a));
        ring.append(Coordinate(center.x + rr * std::cos(a), center.y + rr * std::sin(a)));
    }
    ring.append(ring.first());

    style::Style style;
    style.fill = style::Fill{QColor(0, 200, 0, 255)};
    style.stroke.reset();
    auto feature = std::make_shared<Feature>(
        QStringLiteral("large"), std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring}));
    feature->setStyle(style);

    Map map;
    source::VectorSource src;
    src.addFeature(feature);
    addVectorLayer(map, src);
    map.setViewportSize(size.width(), size.height());
    map.view()->setCenter(center);
    map.view()->setResolution(res);
    map.view()->setPitch(55.0);
    map.view()->setRotation(0.0);
    render::MapCamera camera;
    camera.setViewportSize(size);
    camera.updateFromView(*map.view(), 0.0);

    const double ve = 5.0;
    auto sampler = [&terrain, ve](const Coordinate& c, double* z) {
        const Coordinate ll = proj::toLonLat(c);
        float e = 0.f;
        if (!terrain.sampleElevation(ll.x, ll.y, e) || !std::isfinite(e)) {
            return false;
        }
        *z = static_cast<double>(e) * ve;
        return true;
    };
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    render::VectorStyleRenderer::paint(p, map, camera, sampler);
    p.end();

    // 高密度网格下整个内部区域必须完整填充（不能因细分预算耗尽而局部空洞）
    const int greenCount = countPixels(img, img.rect(), [](const QColor& c) {
        return c.alpha() > 200 && c.green() > 150 && c.red() < 60 && c.blue() < 60;
    });
    QVERIFY2(greenCount > 1500, qPrintable(QStringLiteral("green=%1").arg(greenCount)));

    for (int k = 0; k < 8; ++k) {
        const double a = 2.0 * M_PI * k / 8.0;
        const QPointF local(3000.0 * std::cos(a), 3000.0 * std::sin(a));
        const Coordinate c(center.x + local.x(), center.y + local.y());
        double z = 0.0;
        sampler(c, &z);
        QPointF px;
        QVERIFY(render::VectorStyleRenderer::projectPoint(c, camera.origin(), camera.viewProjection(),
                                                          size, &px, z));
        const QColor color = img.pixelColor(qRound(px.x()), qRound(px.y()));
        QVERIFY2(color.alpha() > 200 && color.green() > 150 && color.red() < 60,
                 qPrintable(QStringLiteral("dir %1 at (%2,%3) color %4")
                                .arg(k).arg(px.x()).arg(px.y()).arg(color.name(QColor::HexArgb))));
    }
}

QTEST_MAIN(TestVectorStyleSymbols)
#include "test_vector_style_symbols.moc"
