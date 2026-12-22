#include "maplite/core/Projection.h"
#include "maplite/core/TileGrid.h"
#include "maplite/render/TerrainMeshBuilder.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/qt/QtCompat.h"

#include <QtTest>
#include <QImage>
#include <QTemporaryDir>
#include <QVector>
#include <algorithm>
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
    void onlineTerrainMbtilesAndSampling();
    void onlineIntegerKeyDecodeAndFallback();
    void onlineLocalRevisionInvalidation();
    void onlineTileAvailability();
    void defaultLocalRevisionAndAvailability();
    void onlineSubTileSamplingAboveMaxZoom();
    void onlineQueryZoomConsistencyForChildPreview();
    void onlineAntimeridianWrapConsistency();
    void onlineCacheEvictionBindsImageAndVersion();
    void onlineSampleTileGridFastPathMatchesSampleElevation();
    void defaultMarginGridMatchesSampleElevation();
    void onlineMarginGridMatchesAcrossTileBorders();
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

void TestTerrain::onlineTerrainMbtilesAndSampling()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(1);
    QVERIFY(src.isValid());
    QVERIFY(src.urlTemplate().contains(QStringLiteral("terrarium")));

    // Seed z=0, x=0, y=0 tile with uniform 1500m elevation in Terrarium encoding:
    // 1500 + 32768 = 34268 = 133 * 256 + 220
    QImage tile(4, 4, QImage::Format_ARGB32);
    tile.fill(qRgb(133, 220, 0));
    MBTilesTileSource cache;
    QVERIFY(cache.openForWrite(src.cacheFilePath()));
    QVERIFY(cache.putRasterTile(TileCoord{0, 0, 0}, tile, "PNG"));
    cache.close();

    // Request z=0 tile from disk cache (offline mode).
    QSignalSpy spy(&src, &OnlineTerrainSource::tileReady);
    src.requestTile(TileCoord{0, 0, 0});
    QCOMPARE(spy.count(), 1);

    // Sampling at activeZoom=1 should fall back to cached ancestor z=0.
    float elev = 0.f;
    QVERIFY(src.sampleElevation(116.4, 39.9, elev));
    QVERIFY(std::abs(elev - 1500.f) < 1.f);

    // Disabling returns false.
    src.setEnabled(false);
    QVERIFY(!src.isValid());
    QVERIFY(!src.sampleElevation(116.4, 39.9, elev));
}

namespace {

QRgb terrariumRgb(int elevMeters)
{
    const int v = elevMeters + 32768;
    return qRgb(v / 256, v % 256, 0);
}

QImage solidTerrariumTile(int elevMeters, int size = 4)
{
    QImage tile(size, size, QImage::Format_ARGB32);
    tile.fill(terrariumRgb(elevMeters));
    return tile;
}

Coordinate tileCenterLonLat(const TileCoord& tc)
{
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const Extent te = grid.tileExtent(tc);
    return proj::toLonLat(Coordinate(0.5 * (te.minX + te.maxX), 0.5 * (te.minY + te.maxY)));
}

void seedDiskTile(OnlineTerrainSource& src, const TileCoord& tc, const QImage& tile)
{
    MBTilesTileSource cache;
    QVERIFY(cache.openForWrite(src.cacheFilePath()));
    QVERIFY(cache.putRasterTile(tc, tile, "PNG"));
    cache.close();
}

QImage gradientTerrariumTile(int size = 16)
{
    QImage tile(size, size, QImage::Format_ARGB32);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const int elev = 100 + x * 40 + y * 3;
            tile.setPixel(x, y, terrariumRgb(elev));
        }
    }
    return tile;
}

Coordinate tilePointLonLat(const TileCoord& tc, double u, double v)
{
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const Extent te = grid.tileExtent(tc);
    const double xMerc = te.minX + (te.maxX - te.minX) * u;
    const double yMerc = te.maxY + (te.minY - te.maxY) * v;
    return proj::toLonLat(Coordinate(xMerc, yMerc));
}

} // namespace

void TestTerrain::onlineIntegerKeyDecodeAndFallback()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(2);

    QImage tile(2, 2, QImage::Format_ARGB32);
    tile.setPixel(0, 0, terrariumRgb(0));
    tile.setPixel(1, 0, terrariumRgb(256));
    tile.setPixel(0, 1, terrariumRgb(512));
    tile.setPixel(1, 1, terrariumRgb(768));

    const TileCoord loaded{2, 1, 1};
    seedDiskTile(src, loaded, tile);
    src.requestTile(loaded);

    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const Extent te = grid.tileExtent(loaded);
    const Coordinate nw = proj::toLonLat(Coordinate(te.minX + 1e-6, te.maxY - 1e-6));
    const Coordinate se = proj::toLonLat(Coordinate(te.maxX - 1e-6, te.minY + 1e-6));
    float eNw = 0.f;
    float eSe = 0.f;
    QVERIFY(src.sampleElevation(nw.x, nw.y, eNw));
    QVERIFY(src.sampleElevation(se.x, se.y, eSe));
    QVERIFY(std::abs(eNw - 0.f) < 2.f);
    QVERIFY(std::abs(eSe - 768.f) < 2.f);

    QVector<float> gridElev(9, 0.f);
    QVERIFY(src.sampleTileGrid(loaded, 3, gridElev.data(), nullptr));
    QVERIFY(std::abs(gridElev[0] - eNw) < 5.f);

    // Finer zoom request with only the parent cached should fall back.
    OnlineTerrainSource fallback;
    fallback.setCacheDirectory(tmp.path() + QStringLiteral("/fallback"));
    fallback.setDiskCacheEnabled(true);
    fallback.setOfflineMode(true);
    fallback.setActiveZoom(3);
    const TileCoord parent{2, 1, 1};
    const TileCoord child{3, 2, 2};
    seedDiskTile(fallback, parent, solidTerrariumTile(1500));
    fallback.requestTile(parent);
    const Coordinate childCenter = tileCenterLonLat(child);
    float elev = 0.f;
    QVERIFY(fallback.sampleElevation(childCenter.x, childCenter.y, elev));
    QVERIFY(std::abs(elev - 1500.f) < 1.f);
}

void TestTerrain::onlineLocalRevisionInvalidation()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(2);

    const TileCoord loaded{2, 1, 1};
    const TileCoord neighbor{2, 2, 1};
    const TileCoord descendant{3, 2, 2};
    const TileCoord distant{2, 3, 3};

    const uint64_t revLoaded0 = src.localRevision(loaded);
    const uint64_t revNeighbor0 = src.localRevision(neighbor);
    const uint64_t revDesc0 = src.localRevision(descendant);
    const uint64_t revDistant0 = src.localRevision(distant);
    const uint64_t global0 = src.revision();

    seedDiskTile(src, loaded, solidTerrariumTile(900));
    src.requestTile(loaded);

    QVERIFY(src.revision() != global0);
    QVERIFY(src.localRevision(loaded) != revLoaded0);
    QVERIFY(src.localRevision(neighbor) != revNeighbor0);
    QVERIFY(src.localRevision(descendant) != revDesc0);
    QCOMPARE(src.localRevision(distant), revDistant0);
}

void TestTerrain::onlineTileAvailability()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);

    const TileCoord loaded{2, 1, 1};
    const TileCoord descendant{3, 2, 2};
    const TileCoord distant{2, 3, 3};

    QVERIFY(!src.hasElevationForTile(loaded));
    QVERIFY(!src.hasElevationForTile(descendant));
    QVERIFY(!src.hasElevationForTile(distant));

    seedDiskTile(src, loaded, solidTerrariumTile(400));
    src.requestTile(loaded);

    QVERIFY(src.hasElevationForTile(loaded));
    QVERIFY(src.hasElevationForTile(descendant));
    QVERIFY(!src.hasElevationForTile(distant));
}

void TestTerrain::defaultLocalRevisionAndAvailability()
{
    ProceduralTerrainSource src(200.f);
    const TileCoord tc{4, 3, 2};
    QCOMPARE(src.localRevision(tc), src.revision());
    QVERIFY(src.hasElevationForTile(tc));
    QVector<float> elev(4, 0.f);
    QVERIFY(src.sampleTileGrid(tc, 2, elev.data(), nullptr));
}

void TestTerrain::onlineSubTileSamplingAboveMaxZoom()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setMaxZoom(12);
    src.setActiveZoom(12);

    const TileCoord parent{12, 2100, 1600};
    seedDiskTile(src, parent, gradientTerrariumTile(16));
    src.requestTile(parent);
    QVERIFY(src.hasElevationForTile(parent));

    const TileCoord westChild{14, parent.x << 2, parent.y << 2};
    const TileCoord eastChild{14, (parent.x << 2) + 2, parent.y << 2};

    QVector<float> westGrid(9, 0.f);
    QVector<float> eastGrid(9, 0.f);
    QVERIFY(src.sampleTileGrid(westChild, 3, westGrid.data(), nullptr));
    QVERIFY(src.sampleTileGrid(eastChild, 3, eastGrid.data(), nullptr));

    float westMax = westGrid[0];
    float eastMin = eastGrid[0];
    for (int i = 0; i < 9; ++i) {
        westMax = std::max(westMax, westGrid[i]);
        eastMin = std::min(eastMin, eastGrid[i]);
    }
    // Distinct sub-regions of the parent gradient, not the entire parent tile.
    QVERIFY(westMax + 20.f < eastMin);

    for (int iy = 0; iy < 3; ++iy) {
        for (int ix = 0; ix < 3; ++ix) {
            const double u = ix / 2.0;
            const double v = iy / 2.0;
            // Inset exact tile edges so lon/lat round-trip stays inside the cached parent.
            const double uSample = std::clamp(u, 1e-6, 1.0 - 1e-6);
            const double vSample = std::clamp(v, 1e-6, 1.0 - 1e-6);
            const Coordinate ll = tilePointLonLat(westChild, uSample, vSample);
            float expected = 0.f;
            QVERIFY(src.sampleElevation(ll.x, ll.y, expected));
            QVERIFY(std::abs(westGrid[iy * 3 + ix] - expected) < 8.f);
        }
    }
}

void TestTerrain::onlineQueryZoomConsistencyForChildPreview()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(4);

    const TileCoord parent{4, 5, 6};
    const TileCoord child{6, (parent.x << 2) + 3, parent.y << 2};
    const TileCoord neighborParent{4, 6, 6};

    QVector<float> grid(4, 0.f);
    QVERIFY(!src.hasElevationForTile(child));
    QVERIFY(!src.sampleTileGrid(child, 2, grid.data(), nullptr));

    // A finer child tile must not make availability true while sampling queries activeZoom.
    seedDiskTile(src, child, solidTerrariumTile(800));
    src.requestTile(child);
    QVERIFY(!src.hasElevationForTile(child));
    QVERIFY(!src.sampleTileGrid(child, 2, grid.data(), nullptr));

    const uint64_t revBeforeParent = src.localRevision(child);
    seedDiskTile(src, parent, solidTerrariumTile(1200));
    src.requestTile(parent);

    QVERIFY(src.hasElevationForTile(child));
    QVERIFY(src.sampleTileGrid(child, 2, grid.data(), nullptr));
    QVERIFY(std::abs(grid[0] - 1200.f) < 2.f);
    QVERIFY(src.localRevision(child) != revBeforeParent);

    const uint64_t revBeforeNeighbor = src.localRevision(child);
    seedDiskTile(src, neighborParent, solidTerrariumTile(300));
    src.requestTile(neighborParent);
    QVERIFY(src.localRevision(child) != revBeforeNeighbor);
}

void TestTerrain::onlineAntimeridianWrapConsistency()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(2);

    const TileCoord west{2, 0, 1};
    const TileCoord east{2, 3, 1};
    seedDiskTile(src, west, solidTerrariumTile(200));
    seedDiskTile(src, east, solidTerrariumTile(1000));
    src.requestTile(west);
    src.requestTile(east);

    const Coordinate westEdge = tilePointLonLat(west, 0.0, 0.5);
    float ePos180 = 0.f;
    float eNeg180 = 0.f;
    float eWest = 0.f;
    QVERIFY(src.sampleElevation(180.0, westEdge.y, ePos180));
    QVERIFY(src.sampleElevation(-180.0, westEdge.y, eNeg180));
    QVERIFY(src.sampleElevation(westEdge.x, westEdge.y, eWest));
    QVERIFY(std::abs(ePos180 - eNeg180) < 1e-3f);
    QVERIFY(std::abs(ePos180 - eWest) < 2.f);
    QVERIFY(std::abs(ePos180 - 200.f) < 2.f);

    QVector<float> eastGrid(9, 0.f);
    QVector<float> westGrid(9, 0.f);
    QVERIFY(src.sampleTileGrid(east, 3, eastGrid.data(), nullptr));
    QVERIFY(src.sampleTileGrid(west, 3, westGrid.data(), nullptr));

    // Eastern edge of the last tile (u=1) wraps to the same meridian as the first tile's west edge.
    QVERIFY(std::abs(eastGrid[1 * 3 + 2] - ePos180) < 2.f);
    QVERIFY(std::abs(westGrid[1 * 3 + 0] - eNeg180) < 2.f);
    QVERIFY(std::abs(eastGrid[1 * 3 + 2] - westGrid[1 * 3 + 0]) < 2.f);
}

void TestTerrain::onlineCacheEvictionBindsImageAndVersion()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(5);
    src.setMemoryCacheCapacity(16);

    const TileCoord first{5, 0, 1};
    const uint64_t revMissing = src.localRevision(first);
    seedDiskTile(src, first, solidTerrariumTile(500));
    src.requestTile(first);
    QVERIFY(src.hasElevationForTile(first));
    const uint64_t revLoaded = src.localRevision(first);
    QVERIFY(revLoaded != revMissing);

    for (int x = 1; x <= 20; ++x) {
        const TileCoord tc{5, x, 1};
        seedDiskTile(src, tc, solidTerrariumTile(100 + x));
        src.requestTile(tc);
        QVERIFY(src.hasElevationForTile(tc));
    }

    QVERIFY(!src.hasElevationForTile(first));
    QCOMPARE(src.localRevision(first), revMissing);
    float elev = 0.f;
    const Coordinate center = tileCenterLonLat(first);
    QVERIFY(!src.sampleElevation(center.x, center.y, elev));

    src.requestTile(first);
    QVERIFY(src.hasElevationForTile(first));
    const uint64_t revReloaded = src.localRevision(first);
    QVERIFY(revReloaded != revMissing);
    QVERIFY(revReloaded != revLoaded);
}

void TestTerrain::onlineSampleTileGridFastPathMatchesSampleElevation()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(3);

    const TileCoord tile{3, 4, 3};
    const TileCoord east{3, 5, 3};
    const TileCoord south{3, 4, 4};
    const TileCoord southEast{3, 5, 4};
    seedDiskTile(src, tile, gradientTerrariumTile(16));
    src.requestTile(tile);

    const int gridSizes[] = {7, 11, 17}; // adaptive LOD segs+1: 6+1, 10+1, 16+1
    for (int n : gridSizes) {
        QVector<float> elev(n * n, 0.f);
        QVector<quint8> valid(n * n, 0);
        QVERIFY(src.sampleTileGrid(tile, n, elev.data(), valid.data()));

        const double denom = static_cast<double>(n - 1);
        for (int iy = 0; iy < n - 1; ++iy) {
            for (int ix = 0; ix < n - 1; ++ix) {
                const int idx = iy * n + ix;
                const double u = static_cast<double>(ix) / denom;
                const double v = static_cast<double>(iy) / denom;
                // Exact north/west edges can round-trip onto an unloaded neighbor tile.
                const double uSample = (ix == 0) ? (u + 1e-9) : u;
                const double vSample = (iy == 0) ? (v + 1e-9) : v;
                const Coordinate ll = tilePointLonLat(tile, uSample, vSample);
                float expected = 0.f;
                QVERIFY(valid[idx] != 0);
                QVERIFY(src.sampleElevation(ll.x, ll.y, expected));
                QVERIFY(std::abs(elev[idx] - expected) <= 1e-3f);
            }
        }
        // Missing E/S/SE neighbors: those borders stay invalid until the tiles load.
        QVERIFY(valid[n - 1] == 0);
        QVERIFY(valid[(n - 1) * n] == 0);
        QVERIFY(valid[n * n - 1] == 0);
        for (int i = 0; i < n; ++i) {
            QVERIFY(valid[i * n + (n - 1)] == 0);
            QVERIFY(valid[(n - 1) * n + i] == 0);
        }
    }

    seedDiskTile(src, east, solidTerrariumTile(1800));
    seedDiskTile(src, south, solidTerrariumTile(400));
    seedDiskTile(src, southEast, solidTerrariumTile(1100));
    src.requestTile(east);
    src.requestTile(south);
    src.requestTile(southEast);

    for (int n : gridSizes) {
        QVector<float> elev(n * n, 0.f);
        QVector<quint8> valid(n * n, 0);
        QVERIFY(src.sampleTileGrid(tile, n, elev.data(), valid.data()));

        const double denom = static_cast<double>(n - 1);
        for (int iy = 0; iy < n; ++iy) {
            for (int ix = 0; ix < n; ++ix) {
                const int idx = iy * n + ix;
                QVERIFY(valid[idx] != 0);
                if (ix < n - 1 && iy < n - 1) {
                    const double u = static_cast<double>(ix) / denom;
                    const double v = static_cast<double>(iy) / denom;
                    const double uSample = (ix == 0) ? (u + 1e-9) : u;
                    const double vSample = (iy == 0) ? (v + 1e-9) : v;
                    const Coordinate ll = tilePointLonLat(tile, uSample, vSample);
                    float expected = 0.f;
                    QVERIFY(src.sampleElevation(ll.x, ll.y, expected));
                    QVERIFY(std::abs(elev[idx] - expected) <= 1e-3f);
                }
            }
        }

        // Exact east/south borders (ix == n-1 / iy == n-1) sample the neighbor tiles.
        QVERIFY(std::abs(elev[n - 1] - 1800.f) < 2.f);
        QVERIFY(std::abs(elev[(n - 1) * n] - 400.f) < 2.f);
        QVERIFY(std::abs(elev[n * n - 1] - 1100.f) < 2.f);

        const Coordinate eastLl = tilePointLonLat(east, 0.0, 0.5);
        float eastElev = 0.f;
        QVERIFY(src.sampleElevation(eastLl.x, eastLl.y, eastElev));
        QVERIFY(std::abs(elev[(n / 2) * n + (n - 1)] - eastElev) < 2.f);
    }
}

void TestTerrain::defaultMarginGridMatchesSampleElevation()
{
    ProceduralTerrainSource src(400.f);
    const TileCoord tile{4, 8, 5};
    const int kSegs = 4;
    const int n = kSegs + 3;
    const double margin = 1.0 / kSegs;
    QVector<float> elev(n * n, 0.f);
    QVector<quint8> valid(n * n, 0);
    QVERIFY(src.sampleTileGridWithMargin(tile, n, margin, elev.data(), valid.data()));

    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const Extent te = grid.tileExtent(tile);
    for (int iy = 0; iy < n; ++iy) {
        for (int ix = 0; ix < n; ++ix) {
            const double u = (ix - 1) / static_cast<double>(kSegs);
            const double v = (iy - 1) / static_cast<double>(kSegs);
            const double xMerc = te.minX + (te.maxX - te.minX) * u;
            const double yMerc = te.maxY + (te.minY - te.maxY) * v;
            const Coordinate ll = proj::toLonLat(Coordinate(xMerc, yMerc));
            float expected = 0.f;
            QVERIFY(src.sampleElevation(ll.x, ll.y, expected));
            const int idx = iy * n + ix;
            QVERIFY(valid[idx] != 0);
            QVERIFY(std::abs(elev[idx] - expected) < 1e-3f);
        }
    }
}

void TestTerrain::onlineMarginGridMatchesAcrossTileBorders()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    OnlineTerrainSource src;
    src.setCacheDirectory(tmp.path());
    src.setDiskCacheEnabled(true);
    src.setOfflineMode(true);
    src.setActiveZoom(3);

    const TileCoord west{3, 4, 3};
    const TileCoord east{3, 5, 3};
    const TileCoord southEast{3, 5, 4};
    // Seed the full 3x3 neighborhood around west/east so every margin sample
    // has a valid neighbor tile.
    for (int y = 2; y <= 4; ++y) {
        for (int x = 3; x <= 6; ++x) {
            const TileCoord tc{3, x, y};
            seedDiskTile(src, tc, gradientTerrariumTile(16));
            src.requestTile(tc);
        }
    }

    const int kSegs = 4;
    const int n = kSegs + 3;
    const double margin = 1.0 / kSegs;
    QVector<float> gridW(n * n, 0.f);
    QVector<float> gridE(n * n, 0.f);
    QVector<quint8> validW(n * n, 0);
    QVector<quint8> validE(n * n, 0);
    QVERIFY(src.sampleTileGridWithMargin(west, n, margin, gridW.data(), validW.data()));
    QVERIFY(src.sampleTileGridWithMargin(east, n, margin, gridE.data(), validE.data()));
    for (int i = 0; i < n * n; ++i) {
        QVERIFY(validW[i] != 0);
        QVERIFY(validE[i] != 0);
    }

    // West tile's extended columns (u = 1.0 and u = 1.25) must read the exact
    // same pixels as the east tile's own columns (u = 0.0 and u = 0.25); the
    // east tile's west margin (u = -0.25) must match the west tile at u = 0.75.
    // Together these form identical symmetric central-difference stencils on
    // both sides of the shared border, so normals match and no lighting seam
    // appears between tiles.
    for (int iy = 0; iy < n; ++iy) {
        const int row = iy * n;
        QVERIFY(std::abs(gridW[row + (kSegs + 1)] - gridE[row + 1]) < 1e-3f);
        QVERIFY(std::abs(gridW[row + (kSegs + 2)] - gridE[row + 2]) < 1e-3f);
        QVERIFY(std::abs(gridE[row + 0] - gridW[row + kSegs]) < 1e-3f);
    }

    // East tile's bottom margin must match the south-east tile's top rows.
    QVector<float> gridSE(n * n, 0.f);
    QVector<quint8> validSE(n * n, 0);
    QVERIFY(src.sampleTileGridWithMargin(southEast, n, margin, gridSE.data(), validSE.data()));
    for (int ix = 0; ix < n; ++ix) {
        QVERIFY(std::abs(gridE[(kSegs + 1) * n + ix] - gridSE[1 * n + ix]) < 1e-3f);
        QVERIFY(std::abs(gridE[(kSegs + 2) * n + ix] - gridSE[2 * n + ix]) < 1e-3f);
    }
}

QTEST_MAIN(TestTerrain)
#include "test_terrain.moc"
