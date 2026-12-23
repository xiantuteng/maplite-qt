#include "maplite/core/Map.h"
#include "maplite/layer/GpuPointLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/render/GpuPointRenderer.h"

#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::layer;
using namespace maplite::qt;

class TestOlGpuPoints : public QObject {
    Q_OBJECT
private slots:
    void layerApiAndCpuFallback();
};

void TestOlGpuPoints::layerApiAndCpuFallback()
{
    GpuPointLayer layer;
    layer.setId(QStringLiteral("gpu"));
    QCOMPARE(layer.layerType(), LayerType::GpuPoint);
    QCOMPARE(layer.pointCount(), 0);
    layer.addPoint(GpuPoint{Coordinate(0.0, 0.0), QColor(255, 0, 0, 255), 14.0f});
    QCOMPARE(layer.pointCount(), 1);
    layer.addPoints({GpuPoint{Coordinate(2000000.0, 0.0), QColor(0, 0, 255, 255), 10.0f},
                     GpuPoint{Coordinate(-2000000.0, 0.0), QColor(0, 255, 0, 200), 10.0f}});
    QCOMPARE(layer.pointCount(), 3);
    QCOMPARE(layer.effectiveSize(layer.points().first()), 14.0f);
    layer.setPointSize(20.0f);
    QVERIFY(layer.usePointSize());
    QCOMPARE(layer.effectiveSize(layer.points().first()), 20.0f);
    layer.setPointSize(0.0f);
    QCOMPARE(layer.pointSize(), 1.0f);
    layer.setColor(QColor(10, 20, 30));
    QCOMPARE(layer.color(), QColor(10, 20, 30));

    MapWidget w;
    w.resize(200, 200);
    w.map()->setViewportSize(200, 200);
    w.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w.map()->view()->setZoom(2.0);
    layer.setPointSize(16.0f);
    layer.clearPoints();
    layer.addPoint(GpuPoint{Coordinate(0.0, 0.0), QColor(255, 0, 0, 255), 16.0f});
    // Add via a shared layer to test rendering and CPU fallback.
    auto shared = std::make_shared<GpuPointLayer>();
    shared->setId(QStringLiteral("gpu-layer"));
    shared->addPoint(GpuPoint{Coordinate(0.0, 0.0), QColor(255, 0, 0, 255), 18.0f});
    w.map()->addLayer(shared);
    const QImage img = w.renderToImage(QSize(200, 200), 1.0);
    const QColor center = img.pixelColor(100, 100);
    QVERIFY(center.alpha() > 100);
    QVERIFY(center.red() > 150 && center.blue() < 80);

    // Opacity and zoom range respected.
    shared->setOpacity(0.4);
    const QImage half = w.renderToImage(QSize(200, 200), 1.0);
    QVERIFY(half.pixelColor(100, 100).red() < center.red());
    shared->setOpacity(1.0);
    shared->setMinZoom(10.0);
    const QImage skipped = w.renderToImage(QSize(200, 200), 1.0);
    QVERIFY(!(skipped.pixelColor(100, 100).red() > 180 && skipped.pixelColor(100, 100).blue() < 80));
    shared->setMinZoom(0.0);
    shared->clearPoints();
    QCOMPARE(shared->pointCount(), 0);
}

QTEST_MAIN(TestOlGpuPoints)
#include "test_ol_gpu_points.moc"
