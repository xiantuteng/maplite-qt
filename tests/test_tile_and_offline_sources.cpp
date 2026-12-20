#include "qtopenlayers/source/MBTilesTileSource.h"
#include "qtopenlayers/source/OfflineDirectoryTileSource.h"
#include "qtopenlayers/source/ProceduralTileGenerator.h"
#include "qtopenlayers/source/TileCoord.h"
#include "qtopenlayers/source/XYZTileSource.h"
#include "qtopenlayers/qt/QtCompat.h"

#include <QtTest>
#include <QDir>
#include <QTemporaryDir>

using namespace ol;
using namespace ol::source;

class TestTileAndOfflineSources : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void urlTemplateExpansion();
    void parentFallbackUv();
    void proceduralTileNotBlank();
    void xyzOfflineFallbackAndDiskCache();
    void xyzPresetSwitchResetsOfflineAndSeparatesDiskCache();
    void xyzProgressiveCenterFirstDiskLoading();
    void offlineDirectoryScan();
    void mbtilesCreateAndRead();
};

void TestTileAndOfflineSources::initTestCase()
{
    ol::qt::registerMetaTypes();
}

void TestTileAndOfflineSources::urlTemplateExpansion()
{
    const TileCoord c{3, 2, 1};
    QCOMPARE(expandTileUrl(QStringLiteral("https://t/{z}/{x}/{y}.png"), c),
             QStringLiteral("https://t/3/2/1.png"));
    // TMS flip: {-y} = 2^3-1-1 = 6
    QCOMPARE(expandTileUrl(QStringLiteral("https://t/{z}/{x}/{-y}.png"), c),
             QStringLiteral("https://t/3/2/6.png"));
    const QString withS = expandTileUrl(QStringLiteral("https://{s}.t/{z}/{x}/{y}.png"), c,
                                        {QStringLiteral("a"), QStringLiteral("b")});
    QVERIFY(withS.startsWith(QStringLiteral("https://")));
    QVERIFY(withS.contains(QStringLiteral("/3/2/1.png")));
}

void TestTileAndOfflineSources::parentFallbackUv()
{
    const ParentTileFallback fb = parentFallback(TileCoord{2, 2, 1}, 1);
    QCOMPARE(fb.parent.z, 1);
    QCOMPARE(fb.parent.x, 1);
    QCOMPARE(fb.parent.y, 0);
    QVERIFY(std::abs(fb.uScale - 0.5f) < 1e-6f);
    QVERIFY(std::abs(fb.vScale - 0.5f) < 1e-6f);
}

void TestTileAndOfflineSources::proceduralTileNotBlank()
{
    const QImage img = ProceduralTileGenerator::generate(TileCoord{1, 0, 0});
    QCOMPARE(img.width(), 256);
    QCOMPARE(img.height(), 256);
    QVERIFY(!img.isNull());
    // Ensure not uniform empty/transparent.
    QVERIFY(img.pixelColor(10, 10).alpha() > 0);
}

void TestTileAndOfflineSources::xyzOfflineFallbackAndDiskCache()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    qputenv("XDG_CACHE_HOME", tmp.path().toUtf8());

    XYZTileSource src;
    src.setOfflineMode(true);
    src.setDiskCacheEnabled(true);
    const TileCoord c{2, 1, 1};
    const QImage a = src.getTile(c);
    QVERIFY(!a.isNull());
    QCOMPARE(a.size(), QSize(256, 256));

    // Second call should hit memory cache.
    const QImage b = src.getTile(c);
    QCOMPARE(b.size(), a.size());
}

void TestTileAndOfflineSources::xyzPresetSwitchResetsOfflineAndSeparatesDiskCache()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    qputenv("XDG_CACHE_HOME", tmp.path().toUtf8());

    XYZTileSource src;
    src.setDiskCacheEnabled(true);
    src.setPreset(BaseMapPreset::OfflineGrid);
    QVERIFY(src.offlineMode());

    QSignalSpy sourceChangedSpy(&src, &XYZTileSource::sourceChanged);
    src.setPreset(BaseMapPreset::OpenStreetMap);
    QVERIFY(!src.offlineMode());
    QCOMPARE(sourceChangedSpy.count(), 1);
    QCOMPARE(src.urlTemplate(), XYZTileSource::presetUrl(BaseMapPreset::OpenStreetMap));

    src.setPreset(BaseMapPreset::OfflineGrid);
    QVERIFY(src.offlineMode());
    src.setUrlTemplate(QStringLiteral("https://example.com/{z}/{x}/{y}.png"));
    QVERIFY(!src.offlineMode());
}

void TestTileAndOfflineSources::xyzProgressiveCenterFirstDiskLoading()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    qputenv("XDG_CACHE_HOME", tmp.path().toUtf8());

    // Pre-populate 3 tiles inside the OpenStreetMap MBTiles cache file.
    const TileCoord farTile{5, 0, 0};
    const TileCoord midTile{5, 10, 10};
    const TileCoord centerTile{5, 15, 15};

    XYZTileSource src;
    QVERIFY(src.diskCacheEnabled());
    src.setCacheDirectory(tmp.path() + QStringLiteral("/custom_cache"));
    src.setPreset(BaseMapPreset::OpenStreetMap);
    const QString mbtilesPath = src.cacheFilePath();
    QVERIFY(mbtilesPath.endsWith(QStringLiteral("/custom_cache/osm.mbtiles")));

    {
        MBTilesTileSource writer;
        QVERIFY(writer.openForWrite(mbtilesPath, {{QStringLiteral("name"), QStringLiteral("osm")}}));
        QVERIFY(writer.putRasterTile(farTile, ProceduralTileGenerator::generate(farTile)));
        QVERIFY(writer.putRasterTile(midTile, ProceduralTileGenerator::generate(midTile)));
        QVERIFY(writer.putRasterTile(centerTile, ProceduralTileGenerator::generate(centerTile)));
        writer.close();
    }

    src.setFocusTile(5, 15.5, 15.5);

    QList<TileCoord> received;
    connect(&src, &XYZTileSource::tileReady, this, [&received](TileCoord c, QImage img) {
        if (!img.isNull()) {
            received.append(c);
        }
    });

    // Request far tile first, then mid, then center.
    src.requestTile(farTile);
    src.requestTile(midTile);
    src.requestTile(centerTile);

    // Nothing should be synchronously pushed inside requestTile().
    QCOMPARE(received.size(), 0);

    // Wait for all 3 async single-tile notifications.
    QTRY_COMPARE_WITH_TIMEOUT(received.size(), 3, 2000);

    // Verify center-first loading order.
    QCOMPARE(received[0], centerTile);
    QCOMPARE(received[1], midTile);
    QCOMPARE(received[2], farTile);

    // Verify disabling cache prevents loading from the MBTiles file.
    src.setDiskCacheEnabled(false);
    QVERIFY(!src.diskCacheEnabled());
    src.setPreset(BaseMapPreset::EsriWorldImagery);
    QVERIFY(!QFile::exists(src.cacheFilePath()));
}

void TestTileAndOfflineSources::offlineDirectoryScan()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString tilePath = tmp.path() + QStringLiteral("/2/1/0.png");
    QDir().mkpath(QFileInfo(tilePath).absolutePath());
    ProceduralTileGenerator::generate(TileCoord{2, 1, 0}).save(tilePath, "PNG");

    OfflineDirectoryTileSource src;
    QVERIFY(src.open(tmp.path()));
    QCOMPARE(src.minZoom(), 2);
    QCOMPARE(src.maxZoom(), 2);
    QVERIFY(src.hasTile(TileCoord{2, 1, 0}));
    QVERIFY(!src.getTile(TileCoord{2, 1, 0}).isNull());
    QVERIFY(src.dataExtent().isValid());
}

void TestTileAndOfflineSources::mbtilesCreateAndRead()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString path = tmp.path() + QStringLiteral("/demo.mbtiles");

    QHash<TileCoord, QImage> tiles;
    tiles.insert(TileCoord{1, 0, 0}, ProceduralTileGenerator::generate(TileCoord{1, 0, 0}));
    tiles.insert(TileCoord{1, 1, 0}, ProceduralTileGenerator::generate(TileCoord{1, 1, 0}));

    QVariantMap meta;
    meta.insert(QStringLiteral("name"), QStringLiteral("demo"));
    meta.insert(QStringLiteral("format"), QStringLiteral("png"));
    meta.insert(QStringLiteral("minzoom"), 1);
    meta.insert(QStringLiteral("maxzoom"), 1);
    meta.insert(QStringLiteral("bounds"), QStringLiteral("-180,-85,180,85"));
    QVERIFY(MBTilesTileSource::createRasterMbtiles(path, meta, tiles));

    MBTilesTileSource src;
    QVERIFY(src.open(path));
    QCOMPARE(src.minZoom(), 1);
    QCOMPARE(src.maxZoom(), 1);
    QCOMPARE(src.format(), QStringLiteral("png"));
    QVERIFY(src.hasTile(TileCoord{1, 0, 0}));
    QVERIFY(!src.getRasterTile(TileCoord{1, 0, 0}).isNull());
    QVERIFY(!src.hasTile(TileCoord{1, 0, 1})); // missing tile
}

QTEST_MAIN(TestTileAndOfflineSources)
#include "test_tile_and_offline_sources.moc"
