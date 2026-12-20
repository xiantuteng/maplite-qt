#include "maplite/core/Projection.h"
#include "maplite/render/TerrainMeshBuilder.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/qt/QtCompat.h"

#include <QtTest>
#include <QImage>
#include <cmath>

using namespace maplite;
using namespace maplite::source;
using namespace maplite::render;

class TestTerrain : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void asciiGridCornersAndBilinear();
    void asciiNoDataAndOutside();
    void terrariumAndGrayscale();
    void proceduralSamples();
    void meshBuilderCountsNormalsSkirtsExaggeration();
};

void TestTerrain::initTestCase()
{
    maplite::qt::registerMetaTypes();
}

void TestTerrain::asciiGridCornersAndBilinear()
{
    AsciiGridTerrainSource src;
    QVERIFY(src.load(QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc")));
    QVERIFY(src.isValid());
    QCOMPARE(src.extentWgs84().minX, 116.0);
    QCOMPARE(src.extentWgs84().minY, 39.0);

    float eCorner = 0.f;
    float ePeak = 0.f;
    // Near NW corner (north-most row in ASC file starts with 100).
    QVERIFY(src.sampleElevation(116.05, 40.20, eCorner));
    QVERIFY(eCorner < 200.f);
    // Peak near center cell (800 in ASC).
    QVERIFY(src.sampleElevation(116.0 + 2.5 * 0.25, 39.0 + 2.5 * 0.25, ePeak));
    QVERIFY(ePeak > 400.f);
    QVERIFY(ePeak > eCorner);
}

void TestTerrain::asciiNoDataAndOutside()
{
    AsciiGridTerrainSource src;
    const char* asc = R"(ncols 2
nrows 2
xllcorner 0
yllcorner 0
cellsize 1
NODATA_VALUE -9999
10 -9999
20 30
)";
    QVERIFY(src.loadFromString(QString::fromUtf8(asc)));
    float e = 0.f;
    QVERIFY(!src.sampleElevation(-1, 0.5, e));
    // Sample near nodata corner should fail when any corner is nodata.
    QVERIFY(!src.sampleElevation(0.75, 0.75, e));
}

void TestTerrain::terrariumAndGrayscale()
{
    QImage gray(2, 2, QImage::Format_ARGB32);
    gray.fill(qRgb(128, 128, 128));
    HeightmapTerrainSource graySrc;
    QVERIFY(graySrc.load(gray, Extent(0, 0, 1, 1), HeightmapTerrainSource::Encoding::Grayscale, 0.f, 100.f));
    float e = 0.f;
    QVERIFY(graySrc.sampleElevation(0.5, 0.5, e));
    QVERIFY(std::abs(e - 50.f) < 1.f);

    QImage terr(1, 1, QImage::Format_ARGB32);
    // elev = 128*256 + 0 + 0/256 - 32768 = 0
    terr.setPixel(0, 0, qRgb(128, 0, 0));
    HeightmapTerrainSource terrSrc;
    QVERIFY(terrSrc.load(terr, Extent(0, 0, 1, 1), HeightmapTerrainSource::Encoding::Terrarium));
    QVERIFY(terrSrc.sampleElevation(0.5, 0.5, e));
    QVERIFY(std::abs(e - 0.f) < 1e-3f);
}

void TestTerrain::proceduralSamples()
{
    ProceduralTerrainSource src(500.f);
    float e1 = 0.f, e2 = 0.f;
    QVERIFY(src.sampleElevation(10, 20, e1));
    QVERIFY(src.sampleElevation(11, 20, e2));
    QVERIFY(std::isfinite(e1));
    QVERIFY(e1 != e2);
}

void TestTerrain::meshBuilderCountsNormalsSkirtsExaggeration()
{
    ProceduralTerrainSource terrain(300.f);
    const Extent tile(-1000, -1000, 1000, 1000);
    TerrainMeshOptions opt;
    opt.resolution = 5;
    opt.verticalExaggeration = 2.0;
    opt.centerLatDeg = 0.0;

    const TerrainMesh mesh = TerrainMeshBuilder::buildTileMesh(TileCoord{5, 1, 1}, tile, terrain, opt);
    QCOMPARE(mesh.vertices.isEmpty(), false);
    // 5x5 grid + skirts (4 edges * 5 * 2 vertices)
    QCOMPARE(mesh.vertices.size(), 5 * 5 + 4 * 5 * 2);
    QVERIFY(mesh.indices.size() >= (5 - 1) * (5 - 1) * 6);

    // Normals on interior grid should be unit-ish and z>=0.
    for (int i = 0; i < 25; ++i) {
        const TerrainVertex& v = mesh.vertices[i];
        const float len = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
        QVERIFY(std::abs(len - 1.f) < 1e-3f);
        QVERIFY(v.nz >= -1e-3f);
    }

    TerrainMeshOptions opt2 = opt;
    opt2.verticalExaggeration = 4.0;
    const TerrainMesh mesh2 = TerrainMeshBuilder::buildTileMesh(TileCoord{5, 1, 1}, tile, terrain, opt2);
    // Peak height should scale ~linearly with exaggeration at same sample.
    float maxZ1 = -1e9f, maxZ2 = -1e9f;
    for (int i = 0; i < 25; ++i) {
        maxZ1 = std::max(maxZ1, mesh.vertices[i].z);
        maxZ2 = std::max(maxZ2, mesh2.vertices[i].z);
    }
    QVERIFY(std::abs(maxZ2 / maxZ1 - 2.0f) < 0.05f);
}

QTEST_MAIN(TestTerrain)
#include "test_terrain.moc"
