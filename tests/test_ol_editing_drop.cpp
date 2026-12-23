#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/VectorSource.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QImage>
#include <QMimeData>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestOlEditingDrop : public QObject {
    Q_OBJECT
private slots:
    void modifyVerticesAndSnap();
    void translateFeature();
    void customFeatureRenderer();
    void dragDropAndDeviceOrientation();
};

void TestOlEditingDrop::modifyVerticesAndSnap()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    source::VectorSource src;
    auto pt = std::make_shared<Feature>(QStringLiteral("p"),
                                        std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    src.addFeature(pt);
    auto line = std::make_shared<Feature>(
        QStringLiteral("line"),
        std::make_shared<geom::LineString>(QVector<Coordinate>{Coordinate(-3000000.0, 0.0),
                                                               Coordinate(3000000.0, 0.0)}));
    src.addFeature(line);

    auto modify = std::make_shared<ModifyInteraction>(&src);
    modify->setTolerancePx(8.0);
    map.addInteraction(modify);
    QSignalSpy startSpy(modify.get(), &ModifyInteraction::modifyStart);
    QSignalSpy endSpy(modify.get(), &ModifyInteraction::modifyEnd);
    QSignalSpy changedSpy(&src, &source::VectorSource::featureChanged);

    const QPointF pCenter = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    const QPointF pTarget = map.getPixelFromCoordinate(Coordinate(3000000.0, 0.0));
    QVERIFY(modify->handlePointerDown(pCenter, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(modify->isDragging());
    QCOMPARE(startSpy.count(), 1);
    QVERIFY(modify->handlePointerMove(pTarget, Qt::NoModifier));
    QVERIFY(src.featureById(QStringLiteral("p"))
                ->geometry()->closestPoint(Coordinate(0, 0))
                .distance2D(Coordinate(3000000.0, 0.0)) < map.view()->resolution());
    QVERIFY(modify->handlePointerUp(pTarget, Qt::LeftButton, Qt::NoModifier));
    QCOMPARE(endSpy.count(), 1);
    QVERIFY(changedSpy.count() >= 1);
    QVERIFY(!modify->isDragging());

    // Dragging empty space does nothing.
    QVERIFY(!modify->handlePointerDown(QPointF(5, 5), Qt::LeftButton, Qt::NoModifier));

    // Snap to snap source point.
    source::VectorSource snapSrc;
    snapSrc.addFeature(std::make_shared<Feature>(
        QStringLiteral("snap"), std::make_shared<geom::Point>(Coordinate(1500000.0, 1500000.0))));
    modify->setSnapSource(&snapSrc);
    modify->setSnapTolerancePx(12.0);
    const QPointF nearSnap = map.getPixelFromCoordinate(Coordinate(1600000.0, 1400000.0));
    const QPointF pCurrent = map.getPixelFromCoordinate(Coordinate(3000000.0, 0.0));
    QVERIFY(modify->handlePointerDown(pCurrent, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(modify->handlePointerMove(nearSnap, Qt::NoModifier));
    const auto snapped = src.featureById(QStringLiteral("p"))->geometry()->closestPoint(
        Coordinate(1500000.0, 1500000.0));
    QVERIFY(snapped.distance2D(Coordinate(1500000.0, 1500000.0)) < 1e-3);
    modify->handlePointerUp(nearSnap, Qt::LeftButton, Qt::NoModifier);

    // Line vertex modification.
    const QPointF lineA = map.getPixelFromCoordinate(Coordinate(-3000000.0, 0.0));
    const QPointF lineB = map.getPixelFromCoordinate(Coordinate(-3000000.0, 3000000.0));
    QVERIFY(modify->handlePointerDown(lineA, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(modify->activeFeatureId() == QStringLiteral("line"));
    QVERIFY(modify->handlePointerMove(lineB, Qt::NoModifier));
    QVERIFY(modify->handlePointerUp(lineB, Qt::LeftButton, Qt::NoModifier));
    const auto* l = dynamic_cast<const geom::LineString*>(src.featureById(QStringLiteral("line"))->geometry().get());
    QVERIFY(l != nullptr);
    QVERIFY(std::abs(l->coordinates().first().y - 3000000.0) < map.view()->resolution());
    modify->setSnapSource(nullptr);
}

void TestOlEditingDrop::translateFeature()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("t"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    auto translate = std::make_shared<TranslateInteraction>(&src);
    translate->setTolerancePx(8.0);
    map.addInteraction(translate);
    QSignalSpy startSpy(translate.get(), &TranslateInteraction::translateStart);
    QSignalSpy endSpy(translate.get(), &TranslateInteraction::translateEnd);

    const QPointF p0 = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    QVERIFY(translate->handlePointerDown(p0, Qt::LeftButton, Qt::NoModifier));
    QCOMPARE(startSpy.count(), 1);
    QVERIFY(translate->handlePointerMove(p0 + QPointF(50.0, 0.0), Qt::NoModifier));
    QVERIFY(translate->handlePointerUp(p0 + QPointF(50.0, 0.0), Qt::LeftButton, Qt::NoModifier));
    QCOMPARE(endSpy.count(), 1);
    const Coordinate moved = src.featureById(QStringLiteral("t"))->geometry()
        ->extent().center();
    const double expectedDx = 50.0 * map.view()->resolution();
    QVERIFY(std::abs(moved.x - expectedDx) < map.view()->resolution());
    QVERIFY(std::abs(moved.y) < 1e-6);
    QVERIFY(!translate->handlePointerDown(QPointF(5, 5), Qt::LeftButton, Qt::NoModifier));
}

void TestOlEditingDrop::customFeatureRenderer()
{
    Map map;
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(0.0);
    map.setViewportSize(200, 200);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("x"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    int calls = 0;
    layer->setCustomFeatureRenderer(
        [&](QPainter& p, const Feature& f, const render::VectorStyleRenderContext& ctx, double) {
            Q_UNUSED(f);
            ++calls;
            QPointF pt;
            if (render::VectorStyleRenderer::projectPoint(Coordinate(0, 0), ctx.origin,
                                                           ctx.mvp, ctx.viewport, &pt)) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 200, 0));
                p.drawEllipse(pt, 10.0, 10.0);
            }
        });
    map.addLayer(layer);
    render::MapCamera cam;
    cam.setViewportSize(QSize(200, 200));
    cam.updateFromView(*map.view());
    QImage img(200, 200, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        render::VectorStyleRenderer::paint(p, map, cam);
    }
    QCOMPARE(calls, 1);
    const QColor center = img.pixelColor(100, 100);
    QVERIFY(center.green() > 150 && center.red() < 50);
}

void TestOlEditingDrop::dragDropAndDeviceOrientation()
{
    MapWidget w;
    w.resize(400, 300);
    w.show();
    QCoreApplication::processEvents();
    w.map()->setViewportSize(400, 300);
    const int before = w.demoVectorSource()->count();

    auto sendDrop = [&](QMimeData& mime) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        QDragEnterEvent enter(QPoint(100, 100), Qt::CopyAction, &mime, Qt::LeftButton,
                              Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &enter);
        QDropEvent drop(QPointF(100, 100), Qt::CopyAction, &mime, Qt::LeftButton,
                        Qt::NoModifier);
#else
        QDragEnterEvent enter(QPoint(100, 100), Qt::CopyAction, &mime, Qt::LeftButton,
                              Qt::NoModifier);
        QCoreApplication::sendEvent(&w, &enter);
        QDropEvent drop(QPoint(100, 100), Qt::CopyAction, &mime, Qt::LeftButton,
                        Qt::NoModifier);
#endif
        QCoreApplication::sendEvent(&w, &drop);
    };

    QMimeData mime;
    mime.setText(QStringLiteral("{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\",\"properties\":{\"name\":\"drop\"},\"geometry\":{\"type\":\"Point\",\"coordinates\":[116.4,39.9]}}]}"));
    QSignalSpy dropSpy(&w, &MapWidget::fileDropped);
    sendDrop(mime);
    QCOMPARE(w.demoVectorSource()->count(), before + 1);
    QCOMPARE(dropSpy.count(), 1);

    // WKT text drop.
    QMimeData wktMime;
    wktMime.setText(QStringLiteral("POINT (116.5 39.8)"));
    QSignalSpy failSpy(&w, &MapWidget::fileDropFailed);
    sendDrop(wktMime);
    QCOMPARE(w.demoVectorSource()->count(), before + 2);
    QCOMPARE(failSpy.count(), 0);

    // Local KML file drop.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString kmlPath = dir.path() + QStringLiteral("/pt.kml");
    QFile f(kmlPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("<kml><Placemark><name>K</name><Point><coordinates>116.6,39.7</coordinates></Point></Placemark></kml>");
    f.close();
    QMimeData fileMime;
    fileMime.setUrls({QUrl::fromLocalFile(kmlPath)});
    sendDrop(fileMime);
    QCOMPARE(w.demoVectorSource()->count(), before + 3);

    // Unsupported text fails gracefully.
    QMimeData badMime;
    badMime.setText(QStringLiteral("not geodata"));
    sendDrop(badMime);
    QCOMPARE(failSpy.count(), 1);

    // Device orientation updates map rotation (negative heading).
    w.setDeviceOrientation(90.0);
    QVERIFY(std::abs(w.map()->view()->rotation() + 3.14159265358979323846 * 0.5) < 1e-6);
}

QTEST_MAIN(TestOlEditingDrop)
#include "test_ol_editing_drop.moc"
