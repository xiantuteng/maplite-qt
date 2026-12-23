#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/qt/MapControls.h"
#include "maplite/qt/MapWidget.h"

#include <QLabel>
#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestOlUiControls : public QObject {
    Q_OBJECT
private slots:
    void rotateMouseAttributionLegend();
    void overviewAndFullscreenAndGeolocation();
};

void TestOlUiControls::rotateMouseAttributionLegend()
{
    MapWidget w;
    w.resize(800, 600);
    w.show();
    QCoreApplication::processEvents();
    w.map()->setViewportSize(800, 600);
    View* view = w.map()->view();

    RotateControlWidget* rotate = w.addRotateControl();
    QVERIFY(rotate != nullptr);
    view->setRotation(0.5);
    view->setPitch(20.0);
    QCoreApplication::processEvents();
    QVERIFY(std::abs(rotate->rotationDeg() - 0.5 * 180.0 / 3.14159265358979323846) < 1e-4);
    QVERIFY(std::abs(rotate->pitchDeg() - 20.0) < 1e-6);
    QSignalSpy resetSpy(rotate, &RotateControlWidget::resetRequested);
    QTest::mouseClick(rotate, Qt::LeftButton);
    QCOMPARE(resetSpy.count(), 1);
    QVERIFY(std::abs(view->rotation()) < 1e-9);
    QVERIFY(std::abs(view->pitch()) < 1e-9);
    QVERIFY(!rotate->toolTip().isEmpty());

    MousePositionWidget* pos = w.addMousePositionControl();
    QVERIFY(pos != nullptr);
    QMetaObject::invokeMethod(&w, "cursorGeoMoved", Qt::DirectConnection,
                              Q_ARG(double, 116.4), Q_ARG(double, 39.9), Q_ARG(double, 50.0));
    QVERIFY(pos->text().contains(QStringLiteral("116.40000")));
    QVERIFY(pos->text().contains(QStringLiteral("39.90000")));
    QVERIFY(pos->text().contains(QStringLiteral("50.0")));

    AttributionWidget* attr = w.addAttributionControl();
    QVERIFY(attr != nullptr);
    QVERIFY(attr->attributions().contains(QStringLiteral("MapLiteQt Demo")));
    attr->addAttribution(QStringLiteral("© OSM"));
    attr->addAttribution(QStringLiteral("© OSM")); // dedupe
    QCOMPARE(attr->attributions().size(), 2);
    attr->setAutoCollapse(true);
    QVERIFY(attr->autoCollapse());
    QVERIFY(!attr->isExpanded());
    QSignalSpy expSpy(attr, &AttributionWidget::expandedChanged);
    attr->toggleExpanded();
    QVERIFY(attr->isExpanded());
    QCOMPARE(expSpy.count(), 1);
    attr->setAutoCollapse(false);
    QVERIFY(attr->isExpanded());
    attr->removeAttribution(QStringLiteral("© OSM"));
    QCOMPARE(attr->attributions().size(), 1);
    attr->clearAttributions();
    QVERIFY(attr->attributions().isEmpty());
    QVERIFY(!attr->isVisible());

    LegendWidget* legend = w.addLegendControl();
    QVERIFY(legend != nullptr);
    legend->setTitle(QStringLiteral("图例"));
    legend->setEntries({{QColor(Qt::red), QStringLiteral("道路")},
                        {QColor(Qt::blue), QStringLiteral("水系")}});
    QCOMPARE(legend->entries().size(), 2);
    QVERIFY(legend->sizeHint().height() > 30);
    const QSize expanded = legend->sizeHint();
    legend->setCollapsed(true);
    QVERIFY(legend->isCollapsed());
    QVERIFY(legend->sizeHint().height() < expanded.height());
    QImage img(20, 10, QImage::Format_ARGB32);
    img.fill(Qt::green);
    legend->setImage(img);
    QCOMPARE(legend->image().size(), QSize(20, 10));
}

void TestOlUiControls::overviewAndFullscreenAndGeolocation()
{
    MapWidget w;
    w.resize(800, 600);
    w.show();
    QCoreApplication::processEvents();
    w.map()->setViewportSize(800, 600);
    View* view = w.map()->view();
    view->setCenter(proj::fromLonLat(116.4, 39.9));
    view->setZoom(10.0);

    OverviewMapWidget* overview = w.addOverviewMapControl();
    QVERIFY(overview != nullptr);
    QVERIFY(overview->viewExtent().isValid());
    overview->setCustomLayer(QStringLiteral("自定义鹰眼图层"));
    QCOMPARE(overview->customLayer(), QStringLiteral("自定义鹰眼图层"));
    const Coordinate beforeClick = view->center();
    QSignalSpy centerSpy(overview, &OverviewMapWidget::viewCenterRequested);
    QSignalSpy extentSpy(overview, &OverviewMapWidget::viewExtentRequested);
    QTest::mouseClick(overview, Qt::LeftButton, Qt::NoModifier, QPoint(90, 60));
    QCoreApplication::processEvents();
    QCOMPARE(centerSpy.count(), 1);
    QCOMPARE(extentSpy.count(), 1);
    // World extent is EPSG:3857; clicking the overview center jumps to world center (0,0).
    QVERIFY(view->center().distance2D(beforeClick) > 1.0);
    QVERIFY(std::abs(view->center().x) < 1.0);
    QVERIFY(std::abs(view->center().y) < 1.0);

    QWidget* full = w.addFullscreenControl();
    QVERIFY(full != nullptr);
    QVERIFY(!full->toolTip().isEmpty());
    w.toggleFullScreen();
    QCoreApplication::processEvents();
    w.toggleFullScreen();
    QCoreApplication::processEvents();

    view->setCenter(proj::fromLonLat(121.4737, 31.2304));
    QCoreApplication::processEvents();
    w.updateGeolocation(121.4737, 31.2304, 12.5, 45.0, true);
    QWidget* marker = w.overlayWidget(QStringLiteral("geolocation-marker"));
    QVERIFY(marker != nullptr);
    QVERIFY(marker->isVisibleTo(&w));
    QVERIFY(marker->toolTip().contains(QStringLiteral("121.47370")));
    QVERIFY(marker->toolTip().contains(QStringLiteral("12.5")));
    QVERIFY(marker->toolTip().contains(QStringLiteral("45")));
    const QPoint before = marker->pos();
    view->setCenter(proj::fromLonLat(122.0, 31.5));
    QCoreApplication::processEvents();
    QVERIFY(marker->isVisibleTo(&w));
    QVERIFY(marker->pos() != before);
    w.updateGeolocation(121.4737, 31.2304, 12.5, 45.0, false);
    QVERIFY(!marker->isVisible());
}

QTEST_MAIN(TestOlUiControls)
#include "test_ol_ui_controls.moc"
