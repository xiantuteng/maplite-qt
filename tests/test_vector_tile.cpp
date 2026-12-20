#include "qtopenlayers/format/MvtFormat.h"
#include "qtopenlayers/geom/Geometry.h"
#include "qtopenlayers/qt/QtCompat.h"
#include "qtopenlayers/source/VectorTileSource.h"

#include <QtTest>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using namespace ol;
using namespace ol::format;

class TestVectorTile : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void mvtRoundTripPointLinePolygon();
    void mvtGzipRoundTrip();
    void vectorTileFromOfflineDirectory();
};

void TestVectorTile::initTestCase()
{
    ol::qt::registerMetaTypes();
}

namespace {

MvtTile makeSampleTile()
{
    MvtTile tile;
    MvtLayer layer;
    layer.name = QStringLiteral("demo");
    layer.extent = 4096;

    auto pt = std::make_shared<Feature>(
        QStringLiteral("1"),
        std::make_shared<geom::Point>(100, 200));
    pt->properties().insert(QStringLiteral("name"), QStringLiteral("poi"));
    pt->properties().insert(QStringLiteral("rank"), 3);
    pt->properties().insert(QStringLiteral("ok"), true);

    auto line = std::make_shared<Feature>(
        QStringLiteral("2"),
        std::make_shared<geom::LineString>(
            QVector<Coordinate>{Coordinate(0, 0), Coordinate(100, 50), Coordinate(200, 50)}));
    line->properties().insert(QStringLiteral("kind"), QStringLiteral("road"));

    QVector<Coordinate> ring = {
        Coordinate(10, 10), Coordinate(80, 10), Coordinate(80, 60), Coordinate(10, 60), Coordinate(10, 10)
    };
    QVector<Coordinate> hole = {
        Coordinate(30, 25), Coordinate(30, 45), Coordinate(50, 45), Coordinate(50, 25), Coordinate(30, 25)
    };
    auto poly = std::make_shared<Feature>(
        QStringLiteral("3"),
        std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring, hole}));
    poly->properties().insert(QStringLiteral("area"), 12.5);

    layer.features = {pt, line, poly};
    tile.layers = {layer};
    return tile;
}

} // namespace

void TestVectorTile::mvtRoundTripPointLinePolygon()
{
    MvtFormat fmt;
    const MvtTile original = makeSampleTile();
    const QByteArray bytes = fmt.writeTile(original, false);
    QVERIFY(!bytes.isEmpty());

    const MvtTile decoded = fmt.readTile(bytes);
    QCOMPARE(decoded.layers.size(), 1);
    QCOMPARE(decoded.layers[0].name, QStringLiteral("demo"));
    QCOMPARE(decoded.layers[0].features.size(), 3);

    const auto& f0 = decoded.layers[0].features[0];
    QVERIFY(f0->geometry());
    QCOMPARE(f0->geometry()->type(), GeometryType::Point);
    QCOMPARE(f0->property(QStringLiteral("name")).toString(), QStringLiteral("poi"));
    QCOMPARE(f0->property(QStringLiteral("ok")).toBool(), true);

    const auto& f1 = decoded.layers[0].features[1];
    QCOMPARE(f1->geometry()->type(), GeometryType::LineString);

    const auto& f2 = decoded.layers[0].features[2];
    QCOMPARE(f2->geometry()->type(), GeometryType::Polygon);
    const auto* poly = static_cast<geom::Polygon*>(f2->geometry().get());
    QVERIFY(poly->rings().size() >= 1);
}

void TestVectorTile::mvtGzipRoundTrip()
{
    MvtFormat fmt;
    const QByteArray gz = fmt.writeTile(makeSampleTile(), true);
    QVERIFY(gz.size() >= 2);
    QCOMPARE(static_cast<quint8>(gz[0]), 0x1f);
    QCOMPARE(static_cast<quint8>(gz[1]), 0x8b);

    const MvtTile decoded = fmt.readTile(gz);
    QCOMPARE(decoded.layers.size(), 1);
    QCOMPARE(decoded.layers[0].features.size(), 3);
}

void TestVectorTile::vectorTileFromOfflineDirectory()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    MvtFormat fmt;
    const QByteArray bytes = fmt.writeTile(makeSampleTile(), false);
    const QString path = tmp.path() + QStringLiteral("/2/1/0.mvt");
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(f.write(bytes), bytes.size());
    f.close();

    source::VectorTileSource src;
    src.setOfflineDirectory(tmp.path(), QStringLiteral("{z}/{x}/{y}.mvt"));
    QVERIFY(src.hasTile(TileCoord{2, 1, 0}));
    const MvtTile tile = src.getTile(TileCoord{2, 1, 0});
    QCOMPARE(tile.layers.size(), 1);
    QCOMPARE(tile.layers[0].features.size(), 3);
}

QTEST_MAIN(TestVectorTile)
#include "test_vector_tile.moc"
