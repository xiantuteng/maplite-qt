#include "maplite/core/Map.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/VectorSource.h"

#include <QImage>
#include <QPainter>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::style;

class TestOlStyleEnhancements : public QObject {
    Q_OBJECT
private slots:
    void iconCropAndFilters();
    void gradientFillRenders();
};

void TestOlStyleEnhancements::iconCropAndFilters()
{
    QImage red(8, 8, QImage::Format_ARGB32);
    red.fill(QColor(220, 30, 40));
    IconStyle icon;
    icon.image = red;
    QImage out;
    QVERIFY(render::VectorStyleRenderer::loadIconImage(icon, &out));
    QCOMPARE(out.size(), QSize(8, 8));
    QCOMPARE(out.pixelColor(4, 4), QColor(220, 30, 40));

    icon.invert = true;
    QVERIFY(render::VectorStyleRenderer::loadIconImage(icon, &out));
    const QColor inv = out.pixelColor(4, 4);
    QCOMPARE(inv.red(), 255 - 220);
    QCOMPARE(inv.green(), 255 - 30);
    QCOMPARE(inv.blue(), 255 - 40);

    icon.invert = false;
    icon.grayscale = true;
    QVERIFY(render::VectorStyleRenderer::loadIconImage(icon, &out));
    const QColor gray = out.pixelColor(4, 4);
    QVERIFY(std::abs(gray.red() - gray.green()) <= 1 && std::abs(gray.green() - gray.blue()) <= 1);

    icon.grayscale = false;
    icon.crop = QRectF(0.0, 0.0, 0.5, 1.0);
    QVERIFY(render::VectorStyleRenderer::loadIconImage(icon, &out));
    QCOMPARE(out.size(), QSize(4, 8));

    icon.crop = QRectF();
    icon.brightness = 1.0f;
    QVERIFY(render::VectorStyleRenderer::loadIconImage(icon, &out));
    QVERIFY(out.pixelColor(4, 4).red() >= 250);
    icon.brightness = 0.0f;
    icon.contrast = -0.5f;
    QVERIFY(render::VectorStyleRenderer::loadIconImage(icon, &out));
    QVERIFY(out.pixelColor(4, 4).red() < 220);
}

void TestOlStyleEnhancements::gradientFillRenders()
{
    Map map;
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(0.0);
    map.view()->setRotation(0.0);
    map.setViewportSize(256, 256);
    source::VectorSource src;
    auto poly = std::make_shared<Feature>(
        QStringLiteral("poly"),
        std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{
            {Coordinate(-12000000, -12000000), Coordinate(12000000, -12000000),
             Coordinate(12000000, 12000000), Coordinate(-12000000, 12000000),
             Coordinate(-12000000, -12000000)}}));
    src.addFeature(poly);
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    Style st;
    st.stroke.reset();
    Fill fill;
    fill.gradientStops = {{0.0, QColor(255, 0, 0)}, {1.0, QColor(0, 0, 255)}};
    fill.gradientType = Fill::GradientType::Linear;
    fill.gradientStart = QPointF(0.0, 0.0);
    fill.gradientEnd = QPointF(1.0, 0.0);
    st.fill = fill;
    layer->setStyle(st);
    map.addLayer(layer);

    render::MapCamera cam;
    cam.setViewportSize(QSize(256, 256));
    cam.updateFromView(*map.view());
    QImage img(256, 256, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        render::VectorStyleRenderer::paint(p, map, cam);
    }
    const QColor left = img.pixelColor(90, 128);
    const QColor right = img.pixelColor(166, 128);
    QVERIFY(left.alpha() > 0);
    QVERIFY(right.alpha() > 0);
    QVERIFY2(left.red() > left.blue() + 40, "gradient left should be reddish");
    QVERIFY2(right.blue() > right.red() + 40, "gradient right should be bluish");
}

QTEST_MAIN(TestOlStyleEnhancements)
#include "test_ol_style_enhancements.moc"
