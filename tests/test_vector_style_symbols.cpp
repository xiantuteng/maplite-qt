#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/TileGrid.h"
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
    void worldWrapRepeatsVectorFeatures();
    void vectorOverlayTileRasterization();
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

void TestVectorStyleSymbols::vectorOverlayTileRasterization()
{
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const TileCoord tc{4, 8, 5};
    const Extent ext = grid.tileExtent(tc);
    QVERIFY(ext.isValid());
    const double w = ext.width();
    const double h = ext.height();

    Map map;
    source::VectorSource src;

    auto pointFeature = std::make_shared<Feature>(
        QStringLiteral("pt"),
        std::make_shared<geom::Point>(ext.minX + 0.25 * w, ext.maxY - 0.25 * h));
    style::Style pointStyle = symbolOnly();
    style::CircleStyle circle;
    circle.radius = 10.f;
    circle.fill = style::Fill{QColor(255, 0, 0, 255)};
    pointStyle.circle = circle;
    pointFeature->setStyle(pointStyle);
    src.addFeature(pointFeature);

    auto lineFeature = std::make_shared<Feature>(
        QStringLiteral("line"),
        std::make_shared<geom::LineString>(QVector<Coordinate>{
            Coordinate(ext.minX + 0.2 * w, ext.maxY - 0.75 * h),
            Coordinate(ext.minX + 0.8 * w, ext.maxY - 0.75 * h)}));
    style::Style lineStyle;
    lineStyle.fill.reset();
    style::Stroke stroke;
    stroke.color = QColor(0, 0, 255, 255);
    stroke.width = 4.0f;
    stroke.lineCap = Qt::FlatCap;
    lineStyle.stroke = stroke;
    lineFeature->setStyle(lineStyle);
    src.addFeature(lineFeature);

    QVector<Coordinate> ring;
    ring << Coordinate(ext.minX + 0.6 * w, ext.maxY - 0.4 * h)
         << Coordinate(ext.minX + 0.8 * w, ext.maxY - 0.4 * h)
         << Coordinate(ext.minX + 0.8 * w, ext.maxY - 0.2 * h)
         << Coordinate(ext.minX + 0.6 * w, ext.maxY - 0.2 * h)
         << Coordinate(ext.minX + 0.6 * w, ext.maxY - 0.4 * h);
    auto polyFeature = std::make_shared<Feature>(
        QStringLiteral("poly"), std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring}));
    style::Style polyStyle;
    polyStyle.fill = style::Fill{QColor(0, 200, 0, 255)};
    polyStyle.stroke.reset();
    polyFeature->setStyle(polyStyle);
    src.addFeature(polyFeature);
    addVectorLayer(map, src);
    map.view()->setCenter(ext.center());
    map.view()->setResolution(grid.resolution(tc.z));

    QImage tile(256, 256, QImage::Format_ARGB32_Premultiplied);
    tile.fill(Qt::transparent);
    QPainter p(&tile);
    render::VectorStyleRenderer::paintTile(p, map, ext, 256, grid.resolution(tc.z));
    p.end();

    // 瓦片左上角为西北角：(0.25,0.25) -> (64,64)
    QVERIFY(tile.pixelColor(64, 64).red() > 200 && tile.pixelColor(64, 64).green() < 60);
    QCOMPARE(qAlpha(tile.pixel(100, 100)), 0);
    // 水平线在 y=0.75*256=192，x 中心 = 128
    QVERIFY(tile.pixelColor(128, 192).blue() > 200 && tile.pixelColor(128, 192).red() < 60);
    // 面填充中心 (0.7*256, 0.3*256)
    QVERIFY(tile.pixelColor(179, 77).green() > 150 && tile.pixelColor(179, 77).red() < 60);
    QCOMPARE(qAlpha(tile.pixel(240, 240)), 0);

    // 非 EPSG:3857 视图投影：要素在视图投影中，纹理需转换到墨卡托瓦片坐标
    Map reprojMap;
    source::VectorSource reprojSrc;
    const Coordinate tileCenter(ext.minX + 0.5 * w, ext.maxY - 0.5 * h);
    const Coordinate centerLonLat = proj::toLonLat(tileCenter);
    auto reprojFeature = std::make_shared<Feature>(
        QStringLiteral("pt"), std::make_shared<geom::Point>(centerLonLat.x, centerLonLat.y));
    style::Style reprojStyle = symbolOnly();
    style::CircleStyle rc;
    rc.radius = 10.f;
    rc.fill = style::Fill{QColor(255, 0, 0, 255)};
    reprojStyle.circle = rc;
    reprojFeature->setStyle(reprojStyle);
    reprojSrc.addFeature(reprojFeature);
    addVectorLayer(reprojMap, reprojSrc);
    reprojMap.view()->setProjection(QStringLiteral("EPSG:4326"));
    reprojMap.view()->setCenter(centerLonLat);
    reprojMap.view()->setResolution(grid.resolution(tc.z));
    QImage reprojTile(256, 256, QImage::Format_ARGB32_Premultiplied);
    reprojTile.fill(Qt::transparent);
    QPainter rp(&reprojTile);
    render::VectorStyleRenderer::paintTile(rp, reprojMap, ext, 256, grid.resolution(tc.z));
    rp.end();
    QVERIFY(reprojTile.pixelColor(128, 128).red() > 200
            && reprojTile.pixelColor(128, 128).green() < 60);
}

QTEST_MAIN(TestVectorStyleSymbols)
#include "test_vector_style_symbols.moc"
