#include "maplite/render/RayPicker.h"
#include "maplite/source/ModelLoader.h"
#include "maplite/qt/QtCompat.h"

#include <QtTest>
#include <QMatrix4x4>

using namespace maplite;
using namespace maplite::source;
using namespace maplite::render;

class TestModelLoaderAndPicker : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void loadObjAssets();
    void badFileFailsGracefully();
    void rayAabbHitAndMiss();
    void rayModelTransformed();
};

void TestModelLoaderAndPicker::initTestCase()
{
    maplite::qt::registerMetaTypes();
}

void TestModelLoaderAndPicker::loadObjAssets()
{
    const QStringList paths = {
        QStringLiteral(MLQT_ASSETS_DIR "/models/landmark_tower.obj"),
        QStringLiteral(MLQT_ASSETS_DIR "/models/modern_building.obj"),
        QStringLiteral(MLQT_ASSETS_DIR "/models/survey_drone.obj"),
    };
    for (const QString& path : paths) {
        auto asset = loadModelFile(path);
        QVERIFY2(asset != nullptr, qPrintable(path));
        QVERIFY(!asset->meshes.empty());
        QVERIFY(asset->totalBounds.valid);
        QVERIFY(!asset->meshes[0].vertices.empty());
        QVERIFY(!asset->meshes[0].indices.empty());
    }
}

void TestModelLoaderAndPicker::badFileFailsGracefully()
{
    QVERIFY(loadModelFile(QStringLiteral("/no/such/model.obj")) == nullptr);
}

void TestModelLoaderAndPicker::rayAabbHitAndMiss()
{
    AABB box;
    box.expand(QVector3D(-1, -1, -1));
    box.expand(QVector3D(1, 1, 1));

    Ray hitRay{QVector3D(0, 0, -5), QVector3D(0, 0, 1)};
    float t0 = 0, t1 = 0;
    QVERIFY(RayPicker::intersectAABB(hitRay, box, t0, t1));
    QVERIFY(t0 > 0);

    Ray missRay{QVector3D(5, 0, -5), QVector3D(0, 0, 1)};
    QVERIFY(!RayPicker::intersectAABB(missRay, box, t0, t1));

    // Back face / behind ray origin should not count as forward hit for tFar<0 cases.
    Ray behind{QVector3D(0, 0, 5), QVector3D(0, 0, 1)};
    QVERIFY(!RayPicker::intersectAABB(behind, box, t0, t1));
}

void TestModelLoaderAndPicker::rayModelTransformed()
{
    AABB local;
    local.expand(QVector3D(-1, 0, -1));
    local.expand(QVector3D(1, 8, 1));

    QMatrix4x4 model;
    model.translate(10, 0, 0);
    model.scale(2.0f);

    Ray ray{QVector3D(10, 4, -20), QVector3D(0, 0, 1)};
    auto t = RayPicker::intersectModel(ray, model, local);
    QVERIFY(t.has_value());
    QVERIFY(*t > 0);

    Ray miss{QVector3D(0, 4, -20), QVector3D(0, 0, 1)};
    QVERIFY(!RayPicker::intersectModel(miss, model, local).has_value());
}

QTEST_MAIN(TestModelLoaderAndPicker)
#include "test_model_loader_and_picker.moc"
