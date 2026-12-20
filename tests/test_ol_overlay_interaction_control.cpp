#include "maplite/control/Control.h"
#include "maplite/core/Map.h"
#include "maplite/core/Overlay.h"
#include "maplite/core/Projection.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/ClusterSource.h"
#include "maplite/source/VectorSource.h"

#include <QtTest>
#include <QSignalSpy>
#include <cmath>

using namespace maplite;

class TestOlOverlayInteractionControl : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void overlayPositioningAndMapManagement();
    void mapPixelCoordinateRoundTrip();
    void selectToleranceAndFeaturesAtPixel();
    void drawPointLinePolygonCircleAbortComplete();
    void scaleLineMetricImperialAndLatitude();
    void drawDoubleClickReleaseDoesNotRestart();
    void selectIgnoresDragRelease();
    void emptyGeometryNotHitByPixel();
    void overlayAllNinePositioningModes();
    void scaleLineExactMetric();
    void qpointerSafeWhenSourceOrMapDestroyed();
};

void TestOlOverlayInteractionControl::initTestCase()
{
    qt::registerMetaTypes();
    proj::ProjectionRegistry::instance().ensureBuiltIns();
}

void TestOlOverlayInteractionControl::overlayPositioningAndMapManagement()
{
    Overlay overlay;
    overlay.setId(QStringLiteral("popup"));
    overlay.setPosition(Coordinate(1, 2));
    overlay.setOffset(0, 0);
    const QSizeF size(100, 40);

    overlay.setPositioning(OverlayPositioning::TopLeft);
    QPointF tl = overlay.computeScreenPosition(QPointF(50, 60), size);
    QCOMPARE(tl, QPointF(50, 60));

    overlay.setPositioning(OverlayPositioning::BottomCenter);
    QPointF bc = overlay.computeScreenPosition(QPointF(50, 60), size);
    QCOMPARE(bc, QPointF(0, 20));

    overlay.setPositioning(OverlayPositioning::CenterCenter);
    QPointF cc = overlay.computeScreenPosition(QPointF(50, 60), size);
    QCOMPARE(cc, QPointF(0, 40));

    overlay.setOffset(10, -5);
    overlay.setPositioning(OverlayPositioning::TopRight);
    QPointF tr = overlay.computeScreenPosition(QPointF(50, 60), size);
    QCOMPARE(tr, QPointF(50 + 10 - 100, 60 - 5));

    overlay.setVisible(false);
    QVERIFY(!overlay.visible());

    Map map;
    auto ov = std::make_shared<Overlay>();
    ov->setId(QStringLiteral("popup"));
    map.addOverlay(ov);
    QCOMPARE(map.overlays().size(), 1);
    QCOMPARE(map.overlayById(QStringLiteral("popup"))->id(), QStringLiteral("popup"));
    QVERIFY(map.removeOverlay(QStringLiteral("popup")));
    QVERIFY(map.overlays().isEmpty());
}

void TestOlOverlayInteractionControl::mapPixelCoordinateRoundTrip()
{
    Map map;
    map.setViewportSize(200, 100);
    map.view()->setCenter(Coordinate(1000, 2000));
    map.view()->setZoom(4.0);
    map.view()->setRotation(0.0);

    const QPointF centerPx(100, 50);
    const Coordinate c = map.getCoordinateFromPixel(centerPx);
    QVERIFY(std::abs(c.x - 1000.0) < 1e-6);
    QVERIFY(std::abs(c.y - 2000.0) < 1e-6);

    const Coordinate world(1000 + 10 * map.view()->resolution(), 2000);
    const QPointF px = map.getPixelFromCoordinate(world);
    QVERIFY(std::abs(px.x() - 110.0) < 1e-6);
    QVERIFY(std::abs(px.y() - 50.0) < 1e-6);

    map.view()->setRotation(0.3);
    const QPointF p(40, 70);
    const Coordinate back = map.getCoordinateFromPixel(p);
    const QPointF again = map.getPixelFromCoordinate(back);
    QVERIFY(std::abs(again.x() - p.x()) < 1e-6);
    QVERIFY(std::abs(again.y() - p.y()) < 1e-6);
}

void TestOlOverlayInteractionControl::selectToleranceAndFeaturesAtPixel()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0, 0));
    map.view()->setResolution(1.0); // 1 map unit / px

    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(QStringLiteral("hit"), std::make_shared<geom::Point>(0, 0)));
    src.addFeature(std::make_shared<Feature>(QStringLiteral("far"), std::make_shared<geom::Point>(50, 50)));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setId(QStringLiteral("v"));
    layer->setSource(&src);
    map.addLayer(layer);

    const QPointF center = map.getPixelFromCoordinate(Coordinate(0, 0));
    QVERIFY(map.hasFeatureAtPixel(center, 6.0));
    QCOMPARE(map.getFeaturesAtPixel(center, 6.0).size(), 1);
    QCOMPARE(map.getFeaturesAtPixel(center, 6.0).first()->id(), QStringLiteral("hit"));

    const QPointF near = map.getPixelFromCoordinate(Coordinate(4, 0));
    QVERIFY(map.hasFeatureAtPixel(near, 6.0));
    QVERIFY(!map.hasFeatureAtPixel(near, 2.0));

    auto select = std::make_shared<SelectInteraction>();
    select->setTolerancePx(6.0);
    map.addInteraction(select);
    QSignalSpy spy(select.get(), &SelectInteraction::selectionChanged);
    QVERIFY(select->handlePointerUp(center, Qt::LeftButton, Qt::NoModifier));
    QCOMPARE(select->selectedFeatures().size(), 1);
    QCOMPARE(spy.count(), 1);
    select->clearSelection();
    QVERIFY(select->selectedFeatures().isEmpty());
}

void TestOlOverlayInteractionControl::drawPointLinePolygonCircleAbortComplete()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0, 0));
    map.view()->setResolution(1.0);

    source::VectorSource target;

    auto click = [&](DrawInteraction& draw, const Coordinate& c) {
        const QPointF px = map.getPixelFromCoordinate(c);
        draw.handlePointerDown(px, Qt::LeftButton, Qt::NoModifier);
        draw.handlePointerUp(px, Qt::LeftButton, Qt::NoModifier);
    };

    {
        DrawInteraction draw(&target, DrawType::Point);
        draw.setMap(&map);
        QSignalSpy endSpy(&draw, &DrawInteraction::drawEnd);
        click(draw, Coordinate(3, 4));
        QCOMPARE(target.count(), 1);
        QCOMPARE(endSpy.count(), 1);
        QCOMPARE(target.features().first()->geometry()->type(), GeometryType::Point);
        target.clear();
    }

    {
        DrawInteraction draw(&target, DrawType::LineString);
        draw.setMap(&map);
        QSignalSpy startSpy(&draw, &DrawInteraction::drawStart);
        QSignalSpy abortSpy(&draw, &DrawInteraction::drawAbort);
        click(draw, Coordinate(0, 0));
        click(draw, Coordinate(10, 0));
        QVERIFY(draw.drawing());
        QCOMPARE(startSpy.count(), 1);
        QVERIFY(draw.handleKey(Qt::Key_Escape, Qt::NoModifier));
        QCOMPARE(abortSpy.count(), 1);
        QCOMPARE(target.count(), 0);
        QVERIFY(!draw.drawing());

        click(draw, Coordinate(0, 0));
        click(draw, Coordinate(8, 0));
        QVERIFY(draw.handleKey(Qt::Key_Return, Qt::NoModifier));
        QCOMPARE(target.count(), 1);
        QCOMPARE(target.features().first()->geometry()->type(), GeometryType::LineString);
        target.clear();
    }

    {
        DrawInteraction draw(&target, DrawType::Polygon);
        draw.setMap(&map);
        click(draw, Coordinate(0, 0));
        click(draw, Coordinate(4, 0));
        click(draw, Coordinate(4, 3));
        const QPointF px = map.getPixelFromCoordinate(Coordinate(4, 3));
        QVERIFY(draw.handleDoubleClick(px, Qt::LeftButton, Qt::NoModifier));
        QCOMPARE(target.count(), 1);
        QCOMPARE(target.features().first()->geometry()->type(), GeometryType::Polygon);
        target.clear();
    }

    {
        DrawInteraction draw(&target, DrawType::Circle);
        draw.setMap(&map);
        const QPointF c0 = map.getPixelFromCoordinate(Coordinate(0, 0));
        const QPointF c1 = map.getPixelFromCoordinate(Coordinate(5, 0));
        draw.handlePointerDown(c0, Qt::LeftButton, Qt::NoModifier);
        draw.handlePointerUp(c0, Qt::LeftButton, Qt::NoModifier);
        QVERIFY(draw.drawing());
        draw.handlePointerMove(c1, Qt::NoModifier);
        QVERIFY(draw.sketch());
        draw.handlePointerDown(c1, Qt::LeftButton, Qt::NoModifier);
        draw.handlePointerUp(c1, Qt::LeftButton, Qt::NoModifier);
        QCOMPARE(target.count(), 1);
        QCOMPARE(target.features().first()->geometry()->type(), GeometryType::Circle);
        const auto* circle = static_cast<geom::Circle*>(target.features().first()->geometry().get());
        QVERIFY(std::abs(circle->radius() - 5.0) < 1e-6);
    }
}

void TestOlOverlayInteractionControl::scaleLineMetricImperialAndLatitude()
{
    View view;
    view.setProjection(QStringLiteral("EPSG:3857"));
    view.setCenter(proj::fromLonLat(0.0, 0.0));
    view.setResolution(1000.0);

    ScaleLineControl scale;
    scale.setUnits(ScaleLineUnits::Metric);
    scale.setMaxWidthPx(100.0);
    const ScaleLineResult eq = scale.compute(view);
    QVERIFY(eq.widthPx > 0.0);
    QVERIFY(eq.widthPx <= 100.0 + 1e-6);
    QVERIFY(!eq.label.isEmpty());
    QVERIFY(eq.suffix == QLatin1String("km") || eq.suffix == QLatin1String("m"));

    view.setCenter(proj::fromLonLat(0.0, 60.0));
    const ScaleLineResult hi = scale.compute(view);
    QVERIFY(hi.widthPx > 0.0);
    QVERIFY(hi.widthPx <= 100.0 + 1e-6);
    // At 60° mercator, ground meters/px is half of map meters/px, so the
    // represented ground distance for the same pixel budget is smaller.
    QVERIFY(hi.count * (hi.suffix == QLatin1String("km") ? 1000.0 : 1.0)
            <= eq.count * (eq.suffix == QLatin1String("km") ? 1000.0 : 1.0) + 1e-6
            || hi.widthPx != eq.widthPx);

    scale.setUnits(ScaleLineUnits::Imperial);
    const ScaleLineResult imp = scale.compute(view);
    QVERIFY(imp.suffix == QLatin1String("mi") || imp.suffix == QLatin1String("ft"));
    QVERIFY(imp.widthPx > 0.0);
    QVERIFY(imp.widthPx <= 100.0 + 1e-6);

    Map map;
    auto ctl = std::make_shared<ScaleLineControl>();
    ctl->setId(QStringLiteral("scale"));
    map.addControl(ctl);
    QCOMPARE(map.controls().size(), 1);
    QVERIFY(map.removeControl(QStringLiteral("scale")));
}

void TestOlOverlayInteractionControl::drawDoubleClickReleaseDoesNotRestart()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0, 0));
    map.view()->setResolution(1.0);
    source::VectorSource target;

    auto click = [&](DrawInteraction& draw, const Coordinate& c) {
        const QPointF px = map.getPixelFromCoordinate(c);
        draw.handlePointerDown(px, Qt::LeftButton, Qt::NoModifier);
        draw.handlePointerUp(px, Qt::LeftButton, Qt::NoModifier);
    };

    {
        DrawInteraction draw(&target, DrawType::LineString);
        draw.setMap(&map);
        click(draw, Coordinate(0, 0));
        click(draw, Coordinate(8, 0));
        const QPointF px = map.getPixelFromCoordinate(Coordinate(8, 0));
        draw.handlePointerDown(px, Qt::LeftButton, Qt::NoModifier);
        QVERIFY(draw.handleDoubleClick(px, Qt::LeftButton, Qt::NoModifier));
        QCOMPARE(target.count(), 1);
        QVERIFY(!draw.drawing());
        draw.handlePointerUp(px, Qt::LeftButton, Qt::NoModifier);
        QCOMPARE(target.count(), 1);
        QVERIFY(!draw.drawing());
        target.clear();
    }

    {
        DrawInteraction draw(&target, DrawType::Polygon);
        draw.setMap(&map);
        click(draw, Coordinate(0, 0));
        click(draw, Coordinate(4, 0));
        click(draw, Coordinate(4, 3));
        const QPointF px = map.getPixelFromCoordinate(Coordinate(4, 3));
        draw.handlePointerDown(px, Qt::LeftButton, Qt::NoModifier);
        QVERIFY(draw.handleDoubleClick(px, Qt::LeftButton, Qt::NoModifier));
        QCOMPARE(target.count(), 1);
        draw.handlePointerUp(px, Qt::LeftButton, Qt::NoModifier);
        QCOMPARE(target.count(), 1);
        QVERIFY(!draw.drawing());
        target.clear();
    }

    {
        DrawInteraction draw(&target, DrawType::Point);
        draw.setMap(&map);
        const QPointF px = map.getPixelFromCoordinate(Coordinate(3, 4));
        draw.handlePointerDown(px, Qt::LeftButton, Qt::NoModifier);
        draw.handlePointerUp(px, Qt::LeftButton, Qt::NoModifier);
        QCOMPARE(target.count(), 1);
        draw.handlePointerDown(px, Qt::LeftButton, Qt::NoModifier);
        draw.handleDoubleClick(px, Qt::LeftButton, Qt::NoModifier);
        draw.handlePointerUp(px, Qt::LeftButton, Qt::NoModifier);
        QCOMPARE(target.count(), 1);
    }
}

void TestOlOverlayInteractionControl::selectIgnoresDragRelease()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0, 0));
    map.view()->setResolution(1.0);

    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(QStringLiteral("hit"), std::make_shared<geom::Point>(0, 0)));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    map.addLayer(layer);

    auto select = std::make_shared<SelectInteraction>();
    map.addInteraction(select);
    const QPointF down = map.getPixelFromCoordinate(Coordinate(0, 0));
    const QPointF dragged(down.x() + 20.0, down.y());
    QVERIFY(!select->handlePointerDown(down, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(!select->handlePointerUp(dragged, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(select->selectedFeatures().isEmpty());

    select->handlePointerDown(down, Qt::LeftButton, Qt::NoModifier);
    QVERIFY(select->handlePointerUp(QPointF(down.x() + 3.0, down.y()), Qt::LeftButton, Qt::NoModifier));
    QCOMPARE(select->selectedFeatures().size(), 1);
}

void TestOlOverlayInteractionControl::emptyGeometryNotHitByPixel()
{
    Map map;
    map.setViewportSize(200, 200);
    map.view()->setCenter(Coordinate(0, 0));
    map.view()->setResolution(1.0);

    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("empty"), std::make_shared<geom::Point>(geom::Point::empty())));
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("empty-poly"), std::make_shared<geom::Polygon>()));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    map.addLayer(layer);

    const QPointF px = map.getPixelFromCoordinate(Coordinate(0, 0));
    QVERIFY(map.getFeaturesAtPixel(px, 50.0).isEmpty());
    QVERIFY(!map.hasFeatureAtPixel(px, 50.0));
}

void TestOlOverlayInteractionControl::overlayAllNinePositioningModes()
{
    Overlay overlay;
    overlay.setOffset(0, 0);
    const QSizeF size(100, 40);
    const QPointF anchor(50, 60);

    overlay.setPositioning(OverlayPositioning::BottomLeft);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(50, 20));
    overlay.setPositioning(OverlayPositioning::BottomCenter);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(0, 20));
    overlay.setPositioning(OverlayPositioning::BottomRight);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(-50, 20));
    overlay.setPositioning(OverlayPositioning::CenterLeft);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(50, 40));
    overlay.setPositioning(OverlayPositioning::CenterCenter);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(0, 40));
    overlay.setPositioning(OverlayPositioning::CenterRight);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(-50, 40));
    overlay.setPositioning(OverlayPositioning::TopLeft);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(50, 60));
    overlay.setPositioning(OverlayPositioning::TopCenter);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(0, 60));
    overlay.setPositioning(OverlayPositioning::TopRight);
    QCOMPARE(overlay.computeScreenPosition(anchor, size), QPointF(-50, 60));
}

void TestOlOverlayInteractionControl::scaleLineExactMetric()
{
    View view;
    view.setProjection(QStringLiteral("EPSG:3857"));
    view.setCenter(proj::fromLonLat(0.0, 0.0));
    view.setResolution(1000.0);

    const ScaleLineResult eq = ScaleLineControl::calculate(
        view.resolution(), view.center(), view.projectionCode(), ScaleLineUnits::Metric, 100.0);
    QCOMPARE(eq.suffix, QStringLiteral("km"));
    QCOMPARE(eq.count, 100.0);
    QVERIFY(std::abs(eq.widthPx - 100.0) < 1e-6);
    QCOMPARE(eq.label, QStringLiteral("100 km"));

    view.setCenter(proj::fromLonLat(0.0, 60.0));
    const ScaleLineResult hi = ScaleLineControl::calculate(
        view.resolution(), view.center(), view.projectionCode(), ScaleLineUnits::Metric, 100.0);
    QCOMPARE(hi.suffix, QStringLiteral("km"));
    QCOMPARE(hi.count, 50.0);
    QVERIFY(std::abs(hi.widthPx - 100.0) < 1e-6);
    QCOMPARE(hi.label, QStringLiteral("50 km"));
}

void TestOlOverlayInteractionControl::qpointerSafeWhenSourceOrMapDestroyed()
{
    auto* src = new source::VectorSource;
    src->addFeature(std::make_shared<Feature>(QStringLiteral("p"), std::make_shared<geom::Point>(0, 0)));
    source::ClusterSource cluster;
    cluster.setSource(src);
    QCOMPARE(cluster.source(), src);
    delete src;
    QCOMPARE(cluster.source(), nullptr);

    auto* map = new Map;
    SelectInteraction select;
    select.setMap(map);
    QCOMPARE(select.map(), map);
    delete map;
    QCOMPARE(select.map(), nullptr);

    auto* target = new source::VectorSource;
    DrawInteraction draw(target, DrawType::Point);
    QCOMPARE(draw.target(), target);
    delete target;
    QCOMPARE(draw.target(), nullptr);
}

QTEST_MAIN(TestOlOverlayInteractionControl)
#include "test_ol_overlay_interaction_control.moc"
