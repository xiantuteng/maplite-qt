#include "qtopenlayers/core/Projection.h"
#include "qtopenlayers/core/TileGrid.h"
#include "qtopenlayers/reproj/TileReprojector.h"
#include "qtopenlayers/qt/QtCompat.h"

#include <QtTest>
#include <QColor>
#include <algorithm>
#include <cmath>

using namespace ol;
using namespace ol::reproj;

class TestTileReprojection : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void sameProjectionPassthrough();
    void mercatorToGeographicKnownPoint();
    void geographicToMercatorRoundTripColor();
    void mercatorToUtm50nProducesOpaquePixels();
    void cacheHitAfterReproject();
};

void TestTileReprojection::initTestCase()
{
    ol::qt::registerMetaTypes();
    proj::ProjectionRegistry::instance().ensureBuiltIns();
}

namespace {

QImage makeSolidTile(const QColor& color, int size = 256)
{
    QImage img(size, size, QImage::Format_ARGB32);
    img.fill(color);
    return img;
}

QImage makeCornerMarkedTile(int size = 256)
{
    // Red top-left, green top-right, blue bottom-left, yellow bottom-right.
    QImage img(size, size, QImage::Format_ARGB32);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const bool right = x >= size / 2;
            const bool bottom = y >= size / 2;
            QColor c;
            if (!right && !bottom) {
                c = Qt::red;
            } else if (right && !bottom) {
                c = Qt::green;
            } else if (!right && bottom) {
                c = Qt::blue;
            } else {
                c = Qt::yellow;
            }
            img.setPixelColor(x, y, c);
        }
    }
    return img;
}

} // namespace

void TestTileReprojection::sameProjectionPassthrough()
{
    TileReprojector reproj;
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    ReprojectRequest req;
    req.srcProjection = QStringLiteral("EPSG:3857");
    req.dstProjection = QStringLiteral("EPSG:3857");
    req.srcGrid = grid;
    req.dstGrid = grid;
    req.dstCoord = TileCoord{1, 0, 0};

    const QImage src = makeSolidTile(QColor(10, 20, 30));
    const QImage out = reproj.reproject(req, [&](const TileCoord& c) {
        return (c == req.dstCoord) ? src : QImage();
    });
    QVERIFY(!out.isNull());
    QCOMPARE(out.pixelColor(128, 128).red(), 10);
}

void TestTileReprojection::mercatorToGeographicKnownPoint()
{
    // Source: entire world at z0 in 3857 as a corner-marked tile.
    // Destination: EPSG:4326 z0 west tile covering [-180,-90,0,90] roughly via grid.
    TileReprojector reproj;
    const TileGrid srcGrid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const TileGrid dstGrid = TileGrid::createForProjection(QStringLiteral("EPSG:4326"));

    ReprojectRequest req;
    req.srcProjection = QStringLiteral("EPSG:3857");
    req.dstProjection = QStringLiteral("EPSG:4326");
    req.srcGrid = srcGrid;
    req.dstGrid = dstGrid;
    req.dstCoord = TileCoord{0, 0, 0}; // western hemisphere tile in geographic grid

    const QImage marked = makeCornerMarkedTile();
    const QImage out = reproj.reproject(req, [&](const TileCoord& c) {
        // Provide world tile at z0.
        if (c.z == 0 && c.x == 0 && c.y == 0) {
            return marked;
        }
        // Also allow finer levels with scaled solid colors if requested.
        return makeSolidTile(Qt::red);
    });

    QVERIFY(!out.isNull());
    QCOMPARE(out.width(), 256);

    // Pixel corresponding to lon=-90, lat=45 should be opaque (sampled from source).
    // Map lon/lat into dst tile pixel.
    const Extent dstExtent = dstGrid.tileExtent(req.dstCoord);
    const double lon = -90.0;
    const double lat = 45.0;
    QVERIFY(dstExtent.contains(lon, lat));
    const double px = (lon - dstExtent.minX) / dstExtent.width() * 256.0 - 0.5;
    const double py = (dstExtent.maxY - lat) / dstExtent.height() * 256.0 - 0.5;
    const int ix = std::clamp(static_cast<int>(std::lround(px)), 0, 255);
    const int iy = std::clamp(static_cast<int>(std::lround(py)), 0, 255);
    QCOMPARE(out.pixelColor(ix, iy).alpha(), 255);
}

void TestTileReprojection::geographicToMercatorRoundTripColor()
{
    TileReprojector reproj;
    const TileGrid geo = TileGrid::createForProjection(QStringLiteral("EPSG:4326"));
    const TileGrid merc = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));

    // Paint a distinctive color into geo tile that covers LonLat(10,50) area at z2.
    const Coordinate p = Coordinate(10.0, 50.0);
    const TileCoord geoTile = geo.tileCoordForCoord(p.x, p.y, 2);
    const QColor marker(200, 50, 80, 255);

    ReprojectRequest req;
    req.srcProjection = QStringLiteral("EPSG:4326");
    req.dstProjection = QStringLiteral("EPSG:3857");
    req.srcGrid = geo;
    req.dstGrid = merc;
    const Coordinate mercP = proj::fromLonLat(10.0, 50.0);
    req.dstCoord = merc.tileCoordForCoord(mercP.x, mercP.y, 3);

    Q_UNUSED(geoTile);
    // Provide marker-colored tiles for any requested source tile so coverage at
    // whatever srcZ the reprojector chooses still samples opaque color.
    const QImage out = reproj.reproject(req, [&](const TileCoord&) {
        return makeSolidTile(marker);
    });

    QVERIFY(!out.isNull());
    int matching = 0;
    for (int y = 0; y < out.height(); y += 2) {
        for (int x = 0; x < out.width(); x += 2) {
            const QColor got = out.pixelColor(x, y);
            if (got.alpha() > 200 && std::abs(got.red() - marker.red()) < 40) {
                ++matching;
            }
        }
    }
    QVERIFY(matching > 50);
}

void TestTileReprojection::mercatorToUtm50nProducesOpaquePixels()
{
    TileReprojector reproj;
    const TileGrid merc = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const TileGrid utm = TileGrid::createForProjection(QStringLiteral("EPSG:32650"));

    const Coordinate beijingLonLat(116.3974, 39.9093);
    const Coordinate utmP = proj::transform(beijingLonLat, QStringLiteral("EPSG:4326"),
                                            QStringLiteral("EPSG:32650"));

    ReprojectRequest req;
    req.srcProjection = QStringLiteral("EPSG:3857");
    req.dstProjection = QStringLiteral("EPSG:32650");
    req.srcGrid = merc;
    req.dstGrid = utm;
    req.dstCoord = utm.tileCoordForCoord(utmP.x, utmP.y, 8);

    const QImage out = reproj.reproject(req, [&](const TileCoord&) {
        return makeSolidTile(QColor(40, 120, 200));
    });
    QVERIFY(!out.isNull());

    // Count opaque pixels — should be many for a local UTM tile over land.
    int opaque = 0;
    for (int y = 0; y < out.height(); y += 4) {
        for (int x = 0; x < out.width(); x += 4) {
            if (out.pixelColor(x, y).alpha() > 0) {
                ++opaque;
            }
        }
    }
    QVERIFY(opaque > 100);
}

void TestTileReprojection::cacheHitAfterReproject()
{
    TileReprojector reproj;
    const TileGrid grid = TileGrid::createForProjection(QStringLiteral("EPSG:3857"));
    const TileGrid geo = TileGrid::createForProjection(QStringLiteral("EPSG:4326"));

    ReprojectRequest req;
    req.srcProjection = QStringLiteral("EPSG:3857");
    req.dstProjection = QStringLiteral("EPSG:4326");
    req.srcGrid = grid;
    req.dstGrid = geo;
    req.dstCoord = TileCoord{0, 1, 0};

    int calls = 0;
    auto provider = [&](const TileCoord&) {
        ++calls;
        return makeSolidTile(Qt::cyan);
    };

    const QImage a = reproj.reproject(req, provider);
    const int callsAfterFirst = calls;
    const QImage b = reproj.reproject(req, provider);
    QCOMPARE(calls, callsAfterFirst); // cache hit, provider not called again
    QCOMPARE(a.pixelColor(10, 10), b.pixelColor(10, 10));
    QVERIFY(reproj.cache().size() >= 1);
}

QTEST_MAIN(TestTileReprojection)
#include "test_tile_reprojection.moc"
