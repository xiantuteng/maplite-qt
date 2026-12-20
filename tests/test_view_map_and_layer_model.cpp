#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/QtCompat.h"

#include <QtTest>
#include <QSignalSpy>
#include <cmath>

using namespace maplite;

class TestViewMapAndLayerModel : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void zoomResolutionRoundTrip();
    void pitchModeConstraints();
    void projectionSwitchTransformsCenter();
    void mapSortsByZIndex();
    void layerListModelBindings();
};

void TestViewMapAndLayerModel::initTestCase()
{
    maplite::qt::registerMetaTypes();
}

void TestViewMapAndLayerModel::zoomResolutionRoundTrip()
{
    View view;
    view.setZoom(5.0);
    const double res = view.resolution();
    view.setResolution(res);
    QVERIFY(std::abs(view.zoom() - 5.0) < 1e-9);
}

void TestViewMapAndLayerModel::pitchModeConstraints()
{
    View view;
    QSignalSpy modeSpy(&view, &View::modeChanged);
    QSignalSpy pitchSpy(&view, &View::pitchChanged);

    view.setMode(ViewMode::Mode2D);
    view.setPitch(30.0);
    QCOMPARE(view.pitch(), 30.0);
    view.setPitch(90.0);
    QCOMPARE(view.pitch(), View::kMaxPitch3D);

    view.setMode(ViewMode::Mode3D);
    QVERIFY(view.pitch() > 0.0);
    view.setPitch(90.0);
    QCOMPARE(view.pitch(), View::kMaxPitch3D);
    QVERIFY(modeSpy.count() >= 1);
    QVERIFY(pitchSpy.count() >= 1);
}

void TestViewMapAndLayerModel::projectionSwitchTransformsCenter()
{
    View view;
    view.setCenter(proj::fromLonLat(116.3974, 39.9093));
    view.setZoom(6.0);
    const double initialMercRes = view.resolution();
    QSignalSpy projSpy(&view, &View::projectionChanged);

    view.setProjection(QStringLiteral("EPSG:4326"));
    QCOMPARE(view.projectionCode(), QStringLiteral("EPSG:4326"));
    QVERIFY(std::abs(view.center().x - 116.3974) < 1e-4);
    QVERIFY(std::abs(view.center().y - 39.9093) < 1e-4);
    // Horizontal span in EPSG:4326 degrees/px matches EPSG:3857 meters/px.
    constexpr double kMetersPerDegree = proj::kEarthRadius * proj::kPi / 180.0;
    QVERIFY(std::abs(view.resolution() * kMetersPerDegree - initialMercRes) / initialMercRes < 1e-6);
    QCOMPARE(projSpy.count(), 1);

    // Switching back to EPSG:3857 should preserve zoom and resolution.
    view.setProjection(QStringLiteral("EPSG:3857"));
    const Coordinate expected = proj::fromLonLat(116.3974, 39.9093);
    QVERIFY(std::hypot(view.center().x - expected.x, view.center().y - expected.y) < 1.0);
    QVERIFY(std::abs(view.zoom() - 6.0) < 1e-6);

    // Switching between meter-based projections preserves resolution.
    view.setProjection(QStringLiteral("EPSG:3395"));
    QVERIFY(std::abs(view.resolution() - initialMercRes) / initialMercRes < 1e-6);
    view.setProjection(QStringLiteral("EPSG:32650"));
    QVERIFY(std::abs(view.resolution() - initialMercRes) / initialMercRes < 1e-6);
}

void TestViewMapAndLayerModel::mapSortsByZIndex()
{
    Map map;
    auto a = std::make_shared<layer::TileLayer>();
    a->setId(QStringLiteral("a"));
    a->setZIndex(10);
    auto b = std::make_shared<layer::VectorLayer>();
    b->setId(QStringLiteral("b"));
    b->setZIndex(1);
    map.addLayer(a);
    map.addLayer(b);
    QCOMPARE(map.layerAt(0)->id(), QStringLiteral("b"));
    QCOMPARE(map.layerAt(1)->id(), QStringLiteral("a"));
}

void TestViewMapAndLayerModel::layerListModelBindings()
{
    Map map;
    auto tile = std::make_shared<layer::TileLayer>();
    tile->setId(QStringLiteral("basemap"));
    tile->setName(QStringLiteral("Base"));
    tile->setOpacity(0.8);
    map.addLayer(tile);

    qt::LayerListModel model;
    model.setMap(&map);
    QCOMPARE(model.rowCount(), 1);

    const QModelIndex idx = model.index(0, 0);
    QCOMPARE(model.data(idx, Qt::DisplayRole).toString(), QStringLiteral("Base"));
    QCOMPARE(model.data(idx, qt::LayerListModel::OpacityRole).toDouble(), 0.8);

    QVERIFY(model.setData(idx, Qt::Unchecked, Qt::CheckStateRole));
    QCOMPARE(tile->visible(), false);

    QSignalSpy resetSpy(&model, &QAbstractItemModel::modelReset);
    auto vec = std::make_shared<layer::VectorLayer>();
    vec->setId(QStringLiteral("vectors"));
    map.addLayer(vec);
    QVERIFY(resetSpy.count() >= 1);
    QCOMPARE(model.rowCount(), 2);
}

QTEST_MAIN(TestViewMapAndLayerModel)
#include "test_view_map_and_layer_model.moc"
