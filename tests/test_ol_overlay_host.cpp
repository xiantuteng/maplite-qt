#include "maplite/core/Map.h"
#include "maplite/core/Overlay.h"
#include "maplite/core/View.h"
#include "maplite/qt/MapWidget.h"

#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestOlOverlayHost : public QObject {
    Q_OBJECT
private slots:
    void positionsWidgetsForAllModes();
    void movesWithViewAndPadding();
    void tooltipAutoHidesAndRemovalWorks();
};

void TestOlOverlayHost::positionsWidgetsForAllModes()
{
    MapWidget w;
    w.resize(800, 600);
    w.show();
    QCoreApplication::processEvents();
    w.map()->setViewportSize(800, 600);
    w.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w.map()->view()->setZoom(2.0);
    w.map()->view()->setRotation(0.0);
    w.map()->view()->setPitch(0.0);
    QCoreApplication::processEvents();

    auto* btn = new QPushButton(QStringLiteral("marker"), &w);
    btn->setToolTip(QStringLiteral("浮层标记"));
    btn->adjustSize();
    const Coordinate pos(0.0, 0.0);
    QVERIFY(w.addOverlayWidget(QStringLiteral("marker"), btn, pos,
                               OverlayPositioning::TopLeft, QPointF(5.0, 6.0)));
    QVERIFY(!w.addOverlayWidget(QStringLiteral("marker"), new QPushButton(&w), pos));
    QCOMPARE(w.overlayWidget(QStringLiteral("marker")), static_cast<QWidget*>(btn));
    QCOMPARE(w.overlayWidgetIds(), QStringList({QStringLiteral("marker")}));
    QCOMPARE(btn->accessibleName(), QStringLiteral("浮层标记"));
    auto overlay = w.map()->overlayById(QStringLiteral("marker"));
    QVERIFY(overlay != nullptr);

    const QPointF anchor = w.map()->getPixelFromCoordinate(pos);
    QVERIFY(std::abs(anchor.x() - 400.0) < 1e-3);
    QVERIFY(std::abs(anchor.y() - 300.0) < 1e-3);
    const QList<OverlayPositioning> modes = {
        OverlayPositioning::TopLeft, OverlayPositioning::TopCenter,
        OverlayPositioning::TopRight, OverlayPositioning::CenterLeft,
        OverlayPositioning::CenterCenter, OverlayPositioning::CenterRight,
        OverlayPositioning::BottomLeft, OverlayPositioning::BottomCenter,
        OverlayPositioning::BottomRight};
    for (OverlayPositioning mode : modes) {
        QVERIFY(w.setOverlayPositioning(QStringLiteral("marker"), mode));
        const QPointF expected = overlay->computeScreenPosition(anchor, QSizeF(btn->size()));
        QVERIFY2(std::abs(btn->pos().x() - std::llround(expected.x())) <= 1,
                 qPrintable(QStringLiteral("mode %1 x %2 vs %3")
                                .arg(static_cast<int>(mode)).arg(btn->pos().x())
                                .arg(expected.x())));
        QVERIFY(std::abs(btn->pos().y() - std::llround(expected.y())) <= 1);
        QVERIFY(btn->isVisible());
    }
    QVERIFY(w.setOverlayPositioning(QStringLiteral("marker"), OverlayPositioning::TopLeft));
    QVERIFY(w.setOverlayOffset(QStringLiteral("marker"), QPointF(12.0, 18.0)));
    const QPointF expected = overlay->computeScreenPosition(anchor, QSizeF(btn->size()));
    QVERIFY(std::abs(btn->pos().x() - std::llround(expected.x())) <= 1);

    // Fixed pixel anchor updates when position changes.
    const Coordinate newPos = proj::fromLonLat(5.0, 5.0);
    QVERIFY(w.setOverlayPosition(QStringLiteral("marker"), newPos));
    const QPointF anchor2 = w.map()->getPixelFromCoordinate(newPos);
    const QPointF expected2 = overlay->computeScreenPosition(anchor2, QSizeF(btn->size()));
    QVERIFY(std::abs(btn->pos().x() - std::llround(expected2.x())) <= 1);
    QVERIFY(!w.setOverlayPosition(QStringLiteral("missing"), newPos));
}

void TestOlOverlayHost::movesWithViewAndPadding()
{
    MapWidget w;
    w.resize(800, 600);
    w.show();
    QCoreApplication::processEvents();
    View* view = w.map()->view();
    w.map()->setViewportSize(800, 600);
    view->setCenter(Coordinate(0.0, 0.0));
    view->setZoom(2.0);
    auto* label = new QLabel(QStringLiteral("popup"), &w);
    label->adjustSize();
    QVERIFY(w.addOverlayWidget(QStringLiteral("popup"), label, Coordinate(0.0, 0.0),
                               OverlayPositioning::CenterCenter));
    const QPoint before = label->pos();
    QCoreApplication::processEvents();
    QVERIFY(std::abs(before.x() - (400 - label->width() / 2)) <= 1);
    QVERIFY(std::abs(before.y() - (300 - label->height() / 2)) <= 1);

    view->setCenter(proj::fromLonLat(1.0, 1.0));
    view->setZoom(4.0);
    QCoreApplication::processEvents();
    const QPoint after = label->pos();
    QVERIFY(after != before);
    const QPointF anchor = w.map()->getPixelFromCoordinate(Coordinate(0.0, 0.0));
    // Overlay anchor coordinate (0,0) is no longer at the view center after panning/zooming.
    QVERIFY(std::abs(anchor.x() - 400.0) > 1.0 || std::abs(anchor.y() - 300.0) > 1.0);

    view->setPadding(50.0, 100.0, 20.0, 30.0);
    QCoreApplication::processEvents();
    const QPointF cc = view->contentCenter(800, 600);
    auto ov = w.map()->overlayById(QStringLiteral("popup"));
    // Overlay is anchored at map center (0,0 after transform?) set to view center for exact check.
    view->setCenter(Coordinate(0.0, 0.0));
    w.setOverlayPosition(QStringLiteral("popup"), Coordinate(0.0, 0.0));
    QCoreApplication::processEvents();
    const QPointF expected = ov->computeScreenPosition(cc, QSizeF(label->size()));
    QVERIFY(std::abs(label->pos().x() - std::llround(expected.x())) <= 1);
    QVERIFY(std::abs(label->pos().y() - std::llround(expected.y())) <= 1);

    w.hideOverlay(QStringLiteral("popup"));
    QVERIFY(!label->isVisible());
    w.setOverlayPosition(QStringLiteral("popup"), Coordinate(10.0, 10.0));
    auto ov2 = w.map()->overlayById(QStringLiteral("popup"));
    ov2->setVisible(true);
    QCoreApplication::processEvents();
    QVERIFY(label->isVisible());
}

void TestOlOverlayHost::tooltipAutoHidesAndRemovalWorks()
{
    MapWidget w;
    w.resize(640, 480);
    w.show();
    QCoreApplication::processEvents();
    w.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w.map()->view()->setZoom(2.0);

    auto* content = new QLabel(QStringLiteral("详情"), &w);
    QVERIFY(w.showOverlayPopup(QStringLiteral("info"), content, Coordinate(0.0, 0.0)) == content);
    QCOMPARE(w.overlayWidget(QStringLiteral("info")), static_cast<QWidget*>(content));
    QVERIFY(content->isVisible());

    QPointer<QWidget> tip = w.showOverlayTooltip(QStringLiteral("tip"), QStringLiteral("悬停提示"),
                                                 Coordinate(0.0, 0.0), 60);
    QVERIFY(!tip.isNull());
    QVERIFY(w.overlayWidget(QStringLiteral("tip")) == tip.data());
    QTRY_VERIFY_WITH_TIMEOUT(tip.isNull() || w.overlayWidget(QStringLiteral("tip")) == nullptr, 500);
    QTRY_VERIFY_WITH_TIMEOUT(w.overlayWidget(QStringLiteral("tip")) == nullptr, 500);

    QPointer<QWidget> guard(content);
    QVERIFY(w.removeOverlayWidget(QStringLiteral("info")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QVERIFY(guard.isNull());
    QVERIFY(!w.removeOverlayWidget(QStringLiteral("info")));
    QVERIFY(w.map()->overlayById(QStringLiteral("info")) == nullptr);

    // Empty id / null widget rejected.
    QVERIFY(!w.addOverlayWidget(QString(), new QLabel(&w), Coordinate(0.0, 0.0)));
    QVERIFY(!w.addOverlayWidget(QStringLiteral("x"), nullptr, Coordinate(0.0, 0.0)));
}

QTEST_MAIN(TestOlOverlayHost)
#include "test_ol_overlay_host.moc"
