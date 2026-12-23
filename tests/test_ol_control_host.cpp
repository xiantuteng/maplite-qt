#include "maplite/core/View.h"
#include "maplite/qt/MapControls.h"
#include "maplite/qt/MapWidget.h"

#include <QCoreApplication>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QToolButton>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestOlControlHost : public QObject {
    Q_OBJECT
private slots:
    void cornerLayoutAndAccessibility();
    void resizeAndMarginRelayout();
    void zoomSliderSyncsWithView();
    void scaleLineWidgetIsHostedAndUpdates();
    void removalDeletesWidgets();
};

void TestOlControlHost::cornerLayoutAndAccessibility()
{
    MapWidget w;
    w.resize(800, 600);
    QCoreApplication::processEvents();

    auto* tl = new QPushButton(QStringLiteral("TL"), &w);
    tl->setToolTip(QStringLiteral("左上按钮"));
    auto* tr = new QPushButton(QStringLiteral("TR"), &w);
    auto* bl = new QPushButton(QStringLiteral("BL"), &w);
    auto* br = new QPushButton(QStringLiteral("BR"), &w);
    QVERIFY(w.addControlWidget(tl, ControlPosition::TopLeft, QStringLiteral("tl")));
    QVERIFY(w.addControlWidget(tr, ControlPosition::TopRight, QStringLiteral("tr")));
    QVERIFY(w.addControlWidget(bl, ControlPosition::BottomLeft, QStringLiteral("bl")));
    QVERIFY(w.addControlWidget(br, ControlPosition::BottomRight, QStringLiteral("br")));
    // Duplicate id rejected.
    auto* dup = new QPushButton(QStringLiteral("DUP"), &w);
    QVERIFY(!w.addControlWidget(dup, ControlPosition::TopLeft, QStringLiteral("tl")));
    delete dup;

    QCOMPARE(w.controlWidget(QStringLiteral("tl")), static_cast<QWidget*>(tl));
    QCOMPARE(w.controlWidget(QStringLiteral("tr")), static_cast<QWidget*>(tr));
    QCOMPARE(w.controlWidgets().size(), 4);
    QCOMPARE(tl->accessibleName(), QStringLiteral("左上按钮"));

    const int margin = w.controlMargin();
    const QWidget* tlDock = tl->parentWidget();
    const QWidget* trDock = tr->parentWidget();
    const QWidget* blDock = bl->parentWidget();
    const QWidget* brDock = br->parentWidget();
    QVERIFY(tlDock && trDock && blDock && brDock);
    QCOMPARE(tlDock->pos(), QPoint(margin, margin));
    QCOMPARE(trDock->y(), margin);
    QCOMPARE(trDock->geometry().right(), w.width() - margin - 1);
    QCOMPARE(blDock->x(), margin);
    QCOMPARE(blDock->geometry().bottom(), w.height() - margin - 1);
    QCOMPARE(brDock->geometry().right(), w.width() - margin - 1);
    QCOMPARE(brDock->geometry().bottom(), w.height() - margin - 1);
    QVERIFY(tlDock != trDock && blDock != brDock);
}

void TestOlControlHost::resizeAndMarginRelayout()
{
    MapWidget w;
    w.resize(600, 400);
    w.show();
    QCoreApplication::processEvents();
    auto* tl = new QPushButton(QStringLiteral("TL"), &w);
    auto* br = new QPushButton(QStringLiteral("BR"), &w);
    QVERIFY(w.addControlWidget(tl, ControlPosition::TopLeft, QStringLiteral("tl")));
    QVERIFY(w.addControlWidget(br, ControlPosition::BottomRight, QStringLiteral("br")));
    w.setControlMargin(20);
    w.resize(1000, 700);
    QCoreApplication::processEvents();
    QCOMPARE(tl->parentWidget()->pos(), QPoint(20, 20));
    QCOMPARE(br->parentWidget()->geometry().right(), 1000 - 20 - 1);
    QCOMPARE(br->parentWidget()->geometry().bottom(), 700 - 20 - 1);
}

void TestOlControlHost::zoomSliderSyncsWithView()
{
    MapWidget w;
    w.resize(800, 600);
    View* view = w.map()->view();
    view->setMinZoom(2.0);
    view->setMaxZoom(16.0);
    view->setZoom(8.0);
    ZoomSliderWidget* sliderWidget = w.addZoomSliderControl(
        ControlPosition::BottomRight, Qt::Horizontal, true);
    QVERIFY(sliderWidget != nullptr);
    QCOMPARE(w.zoomSliderWidget(), sliderWidget);
    QVERIFY(sliderWidget->zoomInButton()->toolTip().size() > 0);
    QVERIFY(sliderWidget->zoomOutButton()->toolTip().size() > 0);
    QCOMPARE(sliderWidget->minZoom(), 2.0);
    QCOMPARE(sliderWidget->maxZoom(), 16.0);
    QVERIFY(std::abs(sliderWidget->zoom() - 8.0) < 1e-6);

    // Slider drives View.
    QSlider* slider = sliderWidget->slider();
    QVERIFY(slider != nullptr);
    const int mid = slider->value();
    slider->setValue(std::min(1000, mid + 100));
    QCoreApplication::processEvents();
    QVERIFY(std::abs(view->zoom() - 8.0) > 0.5);
    QVERIFY(std::abs(view->zoom() - sliderWidget->zoom()) < 1e-6);

    // View drives slider.
    view->setZoom(4.0);
    QCoreApplication::processEvents();
    QVERIFY(std::abs(sliderWidget->zoom() - 4.0) < 1e-6);

    // Buttons step zoom within range.
    const double before = view->zoom();
    sliderWidget->zoomInButton()->click();
    QCoreApplication::processEvents();
    QVERIFY(view->zoom() > before);
    sliderWidget->zoomOutButton()->click();
    QCoreApplication::processEvents();
    QVERIFY(std::abs(view->zoom() - before) < 1e-6);

    // View range changes propagate via viewChanged.
    view->setMaxZoom(12.0);
    QCoreApplication::processEvents();
    QCOMPARE(sliderWidget->maxZoom(), 12.0);

    // Vertical orientation also constructs.
    w.removeZoomSliderControl();
    ZoomSliderWidget* vertical = w.addZoomSliderControl(
        ControlPosition::TopRight, Qt::Vertical, true);
    QVERIFY(vertical != nullptr);
    QVERIFY(vertical->sizeHint().height() > vertical->sizeHint().width());
    w.removeZoomSliderControl();
    QVERIFY(w.zoomSliderWidget() == nullptr);
}

void TestOlControlHost::scaleLineWidgetIsHostedAndUpdates()
{
    MapWidget w;
    w.resize(800, 600);
    View* view = w.map()->view();
    view->setCenter(proj::fromLonLat(116.4, 39.9));
    view->setZoom(12.0);
    w.setScaleLineEnabled(true);
    ScaleLineWidget* sw = w.scaleLineWidget();
    QVERIFY(sw != nullptr);
    QCOMPARE(sw->view(), view);
    QVERIFY(w.scaleLineEnabled());
    QVERIFY(sw->result().widthPx > 1.0);
    QVERIFY(!sw->result().label.isEmpty());
    const double widthAt12 = sw->result().widthPx;
    QVERIFY(widthAt12 <= 100.01);

    sw->setUnits(ScaleLineUnits::Imperial);
    QCOMPARE(sw->units(), ScaleLineUnits::Imperial);
    QVERIFY(!sw->result().label.isEmpty());

    // Zoom change refreshes the control.
    view->setZoom(15.0);
    QCoreApplication::processEvents();
    QVERIFY(sw->result().widthPx > 1.0);
    QVERIFY(sw->sizeHint().width() >= static_cast<int>(sw->result().widthPx));

    w.setScaleLineEnabled(false);
    QVERIFY(w.scaleLineWidget() == nullptr);
    QVERIFY(!w.scaleLineEnabled());
}

void TestOlControlHost::removalDeletesWidgets()
{
    MapWidget w;
    w.resize(400, 300);
    auto* btn = new QPushButton(QStringLiteral("X"), &w);
    QPointer<QPushButton> guard(btn);
    QVERIFY(w.addControlWidget(btn, ControlPosition::TopLeft, QStringLiteral("temp")));
    QVERIFY(w.removeControlWidget(btn));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QVERIFY(guard.isNull());
    QVERIFY(w.controlWidget(QStringLiteral("temp")) == nullptr);
    QVERIFY(w.controlWidgets().isEmpty());
}

QTEST_MAIN(TestOlControlHost)
#include "test_ol_control_host.moc"
