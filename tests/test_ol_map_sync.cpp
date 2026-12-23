#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/qt/MapSyncGroup.h"
#include "maplite/qt/MapWidget.h"

#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestOlMapSync : public QObject {
    Q_OBJECT
private slots:
    void syncsViewsAndAvoidsFeedback();
};

void TestOlMapSync::syncsViewsAndAvoidsFeedback()
{
    MapWidget a;
    MapWidget b;
    MapWidget c;
    a.resize(300, 200);
    b.resize(300, 200);
    c.resize(300, 200);
    MapSyncGroup group;
    group.addMap(&a);
    QCOMPARE(group.count(), 1);
    group.addMap(&b);
    QCOMPARE(group.count(), 2);
    QCOMPARE(group.maps().size(), 2);
    group.addMap(&b); // duplicate ignored
    QCOMPARE(group.count(), 2);
    QSignalSpy syncSpy(&group, &MapSyncGroup::synchronized);

    a.map()->view()->setCenter(proj::fromLonLat(116.4, 39.9));
    a.map()->view()->setZoom(10.0);
    a.map()->view()->setRotation(0.5);
    a.map()->view()->setPitch(30.0);
    QCoreApplication::processEvents();
    QVERIFY(b.map()->view()->center().approximatelyEqual(a.map()->view()->center(), 1e-9));
    QCOMPARE(b.map()->view()->zoom(), 10.0);
    QVERIFY(std::abs(b.map()->view()->rotation() - 0.5) < 1e-9);
    QVERIFY(std::abs(b.map()->view()->pitch() - 30.0) < 1e-9);
    QVERIFY(syncSpy.count() >= 1);

    // Changes from b propagate back to a without infinite feedback.
    const int before = syncSpy.count();
    b.map()->view()->setZoom(6.0);
    QCoreApplication::processEvents();
    QCOMPARE(a.map()->view()->zoom(), 6.0);
    QVERIFY(syncSpy.count() <= before + 2);

    // Options respected.
    group.setSyncRotation(false);
    group.setSyncPitch(false);
    const double rotA = a.map()->view()->rotation();
    const double pitchA = a.map()->view()->pitch();
    b.map()->view()->setRotation(1.0);
    b.map()->view()->setPitch(10.0);
    QCoreApplication::processEvents();
    QVERIFY(std::abs(a.map()->view()->rotation() - rotA) < 1e-9);
    QVERIFY(std::abs(a.map()->view()->pitch() - pitchA) < 1e-9);

    // New member aligns to the first map.
    c.map()->view()->setZoom(2.0);
    group.addMap(&c);
    QCOMPARE(c.map()->view()->zoom(), b.map()->view()->zoom());

    group.removeMap(&b);
    QCOMPARE(group.count(), 2);
    const double zoomBefore = c.map()->view()->zoom();
    b.map()->view()->setZoom(15.0);
    QCoreApplication::processEvents();
    QCOMPARE(c.map()->view()->zoom(), zoomBefore);

    // Destroying a member removes it safely.
    {
        MapWidget temp;
        group.addMap(&temp);
        QCOMPARE(group.count(), 3);
        group.removeMap(&temp);
        QCOMPARE(group.count(), 2);
    }
}

QTEST_MAIN(TestOlMapSync)
#include "test_ol_map_sync.moc"
