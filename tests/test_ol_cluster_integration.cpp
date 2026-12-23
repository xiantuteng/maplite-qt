#include "maplite/core/View.h"
#include "maplite/source/ClusterSource.h"
#include "maplite/source/VectorSource.h"

#include <QSignalSpy>
#include <QtTest>

using namespace maplite;
using namespace maplite::source;

class TestOlClusterIntegration : public QObject {
    Q_OBJECT
private slots:
    void attachToViewRebuildsOnZoom();
    void clusterMembersAndEvents();
};

void TestOlClusterIntegration::attachToViewRebuildsOnZoom()
{
    VectorSource src;
    auto p1 = std::make_shared<Feature>(QStringLiteral("a"),
                                        std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    auto p2 = std::make_shared<Feature>(QStringLiteral("b"),
                                        std::make_shared<geom::Point>(Coordinate(1000.0, 0.0)));
    auto p3 = std::make_shared<Feature>(QStringLiteral("c"),
                                        std::make_shared<geom::Point>(Coordinate(5000.0, 0.0)));
    src.addFeatures({p1, p2, p3});

    View view;
    view.setCenter(Coordinate(0.0, 0.0));
    view.setZoom(5.0);
    ClusterSource cluster;
    cluster.setDistancePx(20.0);
    cluster.setMinDistancePx(0.0);
    cluster.setSource(&src);

    QSignalSpy changed(&cluster, &ClusterSource::clustersChanged);
    cluster.attachToView(&view);
    QCOMPARE(cluster.attachedView(), &view);
    QVERIFY(changed.count() >= 1);
    // At zoom 5, cluster distance is large: all three points collapse into 1 cluster.
    QCOMPARE(cluster.count(), 1);
    QVERIFY(ClusterSource::isClusterFeature(*cluster.features().first()));
    QCOMPARE(cluster.features().first()->property(QStringLiteral("features")).toInt(), 3);

    const int before = changed.count();
    view.setZoom(15.0);
    QVERIFY(changed.count() > before);
    // At zoom 15, points 1000m apart are separate.
    QCOMPARE(cluster.count(), 3);
    QVERIFY(!ClusterSource::isClusterFeature(*cluster.features().first()));

    view.setZoom(5.0);
    QCOMPARE(cluster.count(), 1);
    cluster.setDistancePx(0.0);
    QCOMPARE(cluster.count(), 3);
}

void TestOlClusterIntegration::clusterMembersAndEvents()
{
    VectorSource src;
    auto p1 = std::make_shared<Feature>(QStringLiteral("a"),
                                        std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    auto p2 = std::make_shared<Feature>(QStringLiteral("b"),
                                        std::make_shared<geom::Point>(Coordinate(10.0, 0.0)));
    auto p3 = std::make_shared<Feature>(QStringLiteral("c"),
                                        std::make_shared<geom::Point>(Coordinate(20.0, 0.0)));
    p1->properties().insert(QStringLiteral("weight"), 1);
    p2->properties().insert(QStringLiteral("weight"), 2);
    src.addFeatures({p1, p2, p3});

    ClusterSource cluster;
    cluster.setDistancePx(50.0);
    cluster.setSource(&src);
    cluster.updateForResolution(1.0); // 50 map units cluster radius -> all in one
    QCOMPARE(cluster.count(), 1);
    const auto cf = cluster.features().first();
    QVERIFY(ClusterSource::isClusterFeature(*cf));
    QCOMPARE(cf->property(QStringLiteral("features")).toInt(), 3);
    QCOMPARE(cf->property(QStringLiteral("featureIds")).toStringList(),
             QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
    const auto members = cluster.memberFeatures(cf->id());
    QCOMPARE(members.size(), 3);
    QCOMPARE(members.at(0)->id(), QStringLiteral("a"));

    // Removing a feature triggers rebuild and event.
    QSignalSpy changed(&cluster, &ClusterSource::clustersChanged);
    src.removeFeature(QStringLiteral("b"));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(cluster.memberFeatures(cluster.features().first()->id()).size(), 2);

    // Looking up an original feature id returns that feature; unknown returns empty.
    QCOMPARE(cluster.memberFeatures(QStringLiteral("a")).size(), 1);
    QVERIFY(cluster.memberFeatures(QStringLiteral("missing")).isEmpty());
}

QTEST_MAIN(TestOlClusterIntegration)
#include "test_ol_cluster_integration.moc"
