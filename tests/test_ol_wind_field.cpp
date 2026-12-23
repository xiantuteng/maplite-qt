#include "maplite/core/Map.h"
#include "maplite/layer/WindFieldLayer.h"
#include "maplite/render/WindFieldRenderer.h"

#include <QImage>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::layer;

class TestOlWindField : public QObject {
    Q_OBJECT
private slots:
    void samplingAndRendering();
};

void TestOlWindField::samplingAndRendering()
{
    WindFieldLayer layer;
    QVERIFY(!layer.hasField());
    double u = 0.0, v = 0.0;
    QVERIFY(!layer.sampleWind(Coordinate(0, 0), &u, &v));
    // 2x2 field on [0,1000]x[0,1000]: eastward flow increasing to the east.
    layer.setField(2, 2, {1.f, 3.f, 1.f, 3.f}, {0.f, 0.f, 0.f, 0.f},
                   Extent(0.0, 0.0, 1000.0, 1000.0));
    QVERIFY(layer.hasField());
    QCOMPARE(layer.fieldWidth(), 2);
    QVERIFY(layer.sampleWind(Coordinate(500.0, 500.0), &u, &v));
    QVERIFY(std::abs(u - 2.0) < 1e-5);
    QVERIFY(std::abs(v) < 1e-6);
    QVERIFY(layer.sampleWind(Coordinate(0.0, 0.0), &u, &v));
    QVERIFY(std::abs(u - 1.0) < 1e-5);
    QVERIFY(!layer.sampleWind(Coordinate(-1.0, 0.0), &u, &v));

    // Invalid field resets.
    WindFieldLayer invalid;
    invalid.setField(2, 2, {1.f}, {1.f}, Extent(0, 0, 1, 1));
    QVERIFY(!invalid.hasField());

    layer.setDensity(8);
    layer.setLineLengthPx(30.0);
    layer.setArrowSizePx(7.0);
    layer.setSpeedRange(0.0, 4.0);
    layer.setColorStops({{0.0, QColor(0, 0, 255, 255)}, {1.0, QColor(255, 0, 0, 255)}});
    Map map;
    map.view()->setProjection(QStringLiteral("EPSG:3857"));
    // Put field around origin in 3857 so view center matches.
    layer.setField(2, 2, {1.f, 3.f, 1.f, 3.f}, {0.f, 0.f, 0.f, 0.f},
                   Extent(-500000.0, -500000.0, 500000.0, 500000.0));
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(7.0);
    map.setViewportSize(220, 200);
    render::MapCamera cam;
    cam.setViewportSize(QSize(220, 200));
    cam.updateFromView(*map.view());
    const QImage img = render::WindFieldRenderer::render(layer, map, cam, QSize(220, 200));
    QCOMPARE(img.size(), QSize(220, 200));
    int painted = 0;
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            if (img.pixelColor(x, y).alpha() > 0) ++painted;
        }
    }
    QVERIFY2(painted > 50, "wind field should draw streamlines and arrows");

    // Disabling both rendering modes yields empty output.
    layer.setShowStreamlines(false);
    layer.setShowArrows(false);
    const QImage off = render::WindFieldRenderer::render(layer, map, cam, QSize(220, 200));
    int offPainted = 0;
    for (int y = 0; y < off.height(); ++y)
        for (int x = 0; x < off.width(); ++x)
            if (off.pixelColor(x, y).alpha() > 0) ++offPainted;
    QCOMPARE(offPainted, 0);

    // Animation phase changes rendered output while staying non-empty.
    layer.setShowStreamlines(true);
    layer.setShowArrows(true);
    const QImage p0 = render::WindFieldRenderer::render(layer, map, cam, QSize(220, 200));
    layer.advanceAnimation(1.57);
    const QImage p1 = render::WindFieldRenderer::render(layer, map, cam, QSize(220, 200));
    QVERIFY(p0 != p1);

    // Zoom range respected.
    layer.setMinZoom(12.0);
    const QImage skipped = render::WindFieldRenderer::render(layer, map, cam, QSize(220, 200));
    int skippedPainted = 0;
    for (int y = 0; y < skipped.height(); ++y)
        for (int x = 0; x < skipped.width(); ++x)
            if (skipped.pixelColor(x, y).alpha() > 0) ++skippedPainted;
    QCOMPARE(skippedPainted, 0);
}

QTEST_MAIN(TestOlWindField)
#include "test_ol_wind_field.moc"
