#include "maplite/core/Map.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/VectorSource.h"

#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestOlSelectionNavigation : public QObject {
    Q_OBJECT
private slots:
    void multiSelectModifiers();
    void hoverInteraction();
    void boxSelectAndExtentQuery();
    void customHitTest();
    void navigationConfigKeyboardDoubleClickAnchorZoom();
};

void TestOlSelectionNavigation::multiSelectModifiers()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("p1"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("p2"), std::make_shared<geom::Point>(Coordinate(3000000.0, 0.0))));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    style::Style st;
    st.circle = style::CircleStyle{8.0f, style::Fill{QColor(255, 0, 0)}, style::Stroke{}};
    layer->setStyle(st);
    map.addLayer(layer);

    auto select = std::make_shared<SelectInteraction>();
    select->setTolerancePx(8.0);
    map.addInteraction(select);
    QSignalSpy spy(select.get(), &SelectInteraction::selectionChanged);

    const QPointF p1 = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    const QPointF p2 = map.getPixelFromCoordinate(Coordinate(3000000.0, 0.0));
    auto click = [&](const QPointF& p, Qt::KeyboardModifiers mods) {
        select->handlePointerDown(p, Qt::LeftButton, mods);
        select->handlePointerUp(p, Qt::LeftButton, mods);
    };
    click(p1, Qt::NoModifier);
    QCOMPARE(select->selectedFeatures().size(), 1);
    QCOMPARE(select->selectedFeatures().first()->id(), QStringLiteral("p1"));
    click(p2, Qt::ShiftModifier);
    QCOMPARE(select->selectedFeatures().size(), 2);
    click(p2, Qt::ShiftModifier); // shift keeps existing selection
    QCOMPARE(select->selectedFeatures().size(), 2);
    click(p1, Qt::ControlModifier);
    QCOMPARE(select->selectedFeatures().size(), 1);
    QCOMPARE(select->selectedFeatures().first()->id(), QStringLiteral("p2"));
    click(p1, Qt::NoModifier);
    QCOMPARE(select->selectedFeatures().size(), 1);
    QCOMPARE(select->selectedFeatures().first()->id(), QStringLiteral("p1"));
    QVERIFY(spy.count() >= 4);
    // Drag should not select.
    const int before = spy.count();
    select->handlePointerDown(p1, Qt::LeftButton, Qt::NoModifier);
    select->handlePointerUp(p1 + QPointF(20, 0), Qt::LeftButton, Qt::NoModifier);
    QCOMPARE(spy.count(), before);
}

void TestOlSelectionNavigation::hoverInteraction()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("h1"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    style::Style st;
    st.circle = style::CircleStyle{8.0f, style::Fill{QColor(0, 255, 0)}, style::Stroke{}};
    layer->setStyle(st);
    map.addLayer(layer);

    auto hover = std::make_shared<HoverInteraction>();
    map.addInteraction(hover);
    QSignalSpy enter(hover.get(), &HoverInteraction::featureHovered);
    QSignalSpy leave(hover.get(), &HoverInteraction::featureUnhovered);
    const QPointF p = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    QVERIFY(hover->handlePointerMove(p, Qt::NoModifier));
    QCOMPARE(hover->hoveredFeatures().size(), 1);
    QCOMPARE(enter.count(), 1);
    QCOMPARE(enter.first().first().toString(), QStringLiteral("h1"));
    // Same hover again produces no additional signals.
    hover->handlePointerMove(p, Qt::NoModifier);
    QCOMPARE(enter.count(), 1);
    // Empty location clears hover.
    hover->handlePointerMove(QPointF(5, 5), Qt::NoModifier);
    QVERIFY(hover->hoveredFeatures().isEmpty());
    QCOMPARE(leave.count(), 1);
    QCOMPARE(leave.first().first().toString(), QStringLiteral("h1"));
}

void TestOlSelectionNavigation::boxSelectAndExtentQuery()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("a"), std::make_shared<geom::Point>(Coordinate(-3000000.0, 0.0))));
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("b"), std::make_shared<geom::Point>(Coordinate(3000000.0, 0.0))));
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("c"), std::make_shared<geom::Point>(Coordinate(6000000.0, 0.0))));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    map.addLayer(layer);

    auto box = std::make_shared<BoxSelectInteraction>();
    map.addInteraction(box);
    const QPointF pa = map.getPixelFromCoordinate(Coordinate(-4000000.0, 2000000.0));
    const QPointF pb = map.getPixelFromCoordinate(Coordinate(4000000.0, -2000000.0));
    QVERIFY(box->handlePointerDown(pa, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(box->isDragging());
    QVERIFY(box->handlePointerMove(pb, Qt::NoModifier));
    QVERIFY(!box->boxRect().isEmpty());
    QSignalSpy spy(box.get(), &BoxSelectInteraction::selectionChanged);
    QVERIFY(box->handlePointerUp(pb, Qt::LeftButton, Qt::NoModifier));
    QVERIFY(!box->isDragging());
    QCOMPARE(box->selectedFeatures().size(), 2);
    QCOMPARE(spy.count(), 1);

    // Shift adds without clearing; tiny click box does not clear selection.
    box->handlePointerDown(pa, Qt::LeftButton, Qt::ShiftModifier);
    box->handlePointerUp(pa + QPointF(1, 1), Qt::LeftButton, Qt::ShiftModifier);
    QCOMPARE(box->selectedFeatures().size(), 2);

    // getFeaturesInExtent direct query.
    const Extent e(-4000000.0, -2000000.0, 4000000.0, 2000000.0);
    const auto hits = map.getFeaturesInExtent(e);
    QCOMPARE(hits.size(), 2);
    box->clearSelection();
    QVERIFY(box->selectedFeatures().isEmpty());
}

void TestOlSelectionNavigation::customHitTest()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("far"), std::make_shared<geom::Point>(Coordinate(3000000.0, 3000000.0))));
    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setSource(&src);
    map.addLayer(layer);
    const QPointF center = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    QVERIFY(map.getFeaturesAtPixel(center, 6.0).isEmpty());

    int calls = 0;
    layer->setCustomHitTest([&](const Feature& f, const Coordinate&, double tol) {
        ++calls;
        // Custom tolerance policy: only hit when tolerance radius exceeds 1e6 map units.
        return f.id() == QStringLiteral("far") && tol > 1000000.0;
    });
    const auto hits = map.getFeaturesAtPixel(center, 100.0);
    QVERIFY(calls >= 1);
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits.first()->id(), QStringLiteral("far"));
    // Outside tolerance custom hit test returns false.
    QVERIFY(map.getFeaturesAtPixel(center, 0.5).isEmpty());
    layer->setCustomHitTest({});
    QVERIFY(map.getFeaturesAtPixel(center, 100.0).isEmpty());
}

void TestOlSelectionNavigation::navigationConfigKeyboardDoubleClickAnchorZoom()
{
    MapWidget w;
    w.resize(800, 600);
    w.show();
    QCoreApplication::processEvents();
    w.map()->setViewportSize(800, 600);
    w.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w.map()->view()->setZoom(5.0);
    View* view = w.map()->view();
    QVERIFY(w.dragPanEnabled());
    QVERIFY(w.dragRotateEnabled());
    QVERIFY(w.wheelZoomEnabled());
    QVERIFY(w.doubleClickZoomEnabled());
    QVERIFY(w.keyboardPanZoomEnabled());
    w.setDragPanEnabled(false);
    QVERIFY(!w.dragPanEnabled());
    w.setDragPanEnabled(true);
    w.setDragRotateEnabled(false);
    QVERIFY(!w.dragRotateEnabled());
    w.setDragRotateEnabled(true);
    w.setWheelZoomEnabled(false);
    QVERIFY(!w.wheelZoomEnabled());
    w.setWheelZoomEnabled(true);

    // Keyboard pan right moves map center east.
    const double cx0 = view->center().x;
    QTest::keyClick(&w, Qt::Key_Right);
    QCoreApplication::processEvents();
    QVERIFY(view->center().x > cx0);
    const double z0 = view->zoom();
    QTest::keyClick(&w, Qt::Key_Plus);
    QCoreApplication::processEvents();
    QVERIFY(view->zoom() > z0);
    w.setKeyboardPanZoomEnabled(false);
    const Coordinate cBefore = view->center();
    const double zBefore = view->zoom();
    QTest::keyClick(&w, Qt::Key_Right);
    QTest::keyClick(&w, Qt::Key_Plus);
    QCoreApplication::processEvents();
    QVERIFY(view->center().distance2D(cBefore) < 1e-9);
    QCOMPARE(view->zoom(), zBefore);
    w.setKeyboardPanZoomEnabled(true);

    // Anchor zoom keeps the ground coordinate under the pixel fixed.
    const QPointF pixel(620.0, 180.0);
    const Coordinate groundBefore = w.map()->getCoordinateFromPixel(pixel);
    w.zoomAroundPixel(pixel, view->zoom() + 2.0);
    QCoreApplication::processEvents();
    const Coordinate groundAfter = w.map()->getCoordinateFromPixel(pixel);
    QVERIFY(groundBefore.approximatelyEqual(groundAfter, view->resolution() * 0.1));

    // Double-click zoom can be disabled/enabled.
    const double zoomBefore = view->zoom();
    QTest::mouseDClick(&w, Qt::LeftButton, Qt::NoModifier, QPoint(200, 150));
    QCoreApplication::processEvents();
    QVERIFY(view->zoom() > zoomBefore);
    w.setDoubleClickZoomEnabled(false);
    const double zoomOff = view->zoom();
    QTest::mouseDClick(&w, Qt::LeftButton, Qt::NoModifier, QPoint(200, 150));
    QCoreApplication::processEvents();
    QCOMPARE(view->zoom(), zoomOff);
    w.setDoubleClickZoomEnabled(true);
}

QTEST_MAIN(TestOlSelectionNavigation)
#include "test_ol_selection_navigation.moc"
