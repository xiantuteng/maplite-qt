#include "maplite/source/ServiceParsers.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::source;

namespace {
QString qv(const QString& url, const QString& key)
{
    const QUrlQuery q{QUrl(url)};
    for (const auto& it : q.queryItems(QUrl::FullyDecoded)) {
        if (it.first.compare(key, Qt::CaseInsensitive) == 0) return it.second;
    }
    return {};
}
void appendBE32(QByteArray& b, quint32 v)
{
    for (int i = 3; i >= 0; --i) b.append(static_cast<char>((v >> (i * 8)) & 0xff));
}
void appendBE64(QByteArray& b, quint64 v)
{
    for (int i = 7; i >= 0; --i) b.append(static_cast<char>((v >> (i * 8)) & 0xff));
}
} // namespace

class TestOlServiceParsers : public QObject {
    Q_OBJECT
private slots:
    void arcGis();
    void wfsUtfGridTileJson();
    void zoomifyIiifBing();
    void pmTilesMinimalFixture();
};

void TestOlServiceParsers::arcGis()
{
    const QByteArray meta = R"({
      "tileInfo": {"rows":256,"cols":256,"origin":{"x":-20037508.3427892,"y":20037508.3427892},
        "lods":[{"level":0,"resolution":156543.033928,"scale":591657527.591555},
                {"level":1,"resolution":78271.516964,"scale":295828763.795777}]},
      "fullExtent":{"xmin":-20037508,"ymin":-20037508,"xmax":20037508,"ymax":20037508}
    })";
    bool ok = false;
    const TileGrid grid = ArcGisRestSource::tileGridFromMetadata(meta, &ok);
    QVERIFY(ok);
    QCOMPARE(grid.tileSize(), 256);
    QVERIFY(std::abs(grid.resolution(0) - 156543.033928) < 1e-6);
    QVERIFY(std::abs(grid.origin().x + 20037508.3427892) < 1e-3);
    QCOMPARE(grid.maxZoom(), 1);
    QVERIFY(ArcGisRestSource::tileGridFromMetadata("{}", &ok).resolutions().isEmpty());
    QVERIFY(!ok);

    QCOMPARE(ArcGisRestSource::tileUrl(QStringLiteral("https://svc/MapServer/"),
                                       TileCoord{2, 3, 1}),
             QStringLiteral("https://svc/MapServer/tile/2/1/3"));
    const QString exp = ArcGisRestSource::exportImageUrl(
        QStringLiteral("https://svc/ImageServer"), Extent(0, 0, 100, 50), 640, 320,
        QStringLiteral("4326"), QStringLiteral("jpg"), {{QStringLiteral("f"), QStringLiteral("image")}});
    QCOMPARE(qv(exp, QStringLiteral("bbox")), QStringLiteral("0,0,100,50"));
    QCOMPARE(qv(exp, QStringLiteral("size")), QStringLiteral("640,320"));
    QCOMPARE(qv(exp, QStringLiteral("format")), QStringLiteral("jpg"));
    QVERIFY(exp.contains(QStringLiteral("/exportImage")));
    const QString query = ArcGisRestSource::featureQueryUrl(
        QStringLiteral("https://svc/MapServer"), 2,
        {{QStringLiteral("where"), QStringLiteral("1=1")},
         {QStringLiteral("outFields"), QStringLiteral("*")},
         {QStringLiteral("geometry"), QStringLiteral("-10,-10,10,10")},
         {QStringLiteral("geometryType"), QStringLiteral("esriGeometryEnvelope")}});
    QCOMPARE(qv(query, QStringLiteral("where")), QStringLiteral("1=1"));
    QCOMPARE(qv(query, QStringLiteral("f")), QStringLiteral("json"));
    QVERIFY(query.contains(QStringLiteral("/2/query")));
    QCOMPARE(ArcGisRestSource::applyEditsUrl(QStringLiteral("https://svc/MapServer/"), 3),
             QStringLiteral("https://svc/MapServer/3/applyEdits"));

    const QByteArray response = R"({"features":[
      {"attributes":{"OBJECTID":7,"name":"A"},"geometry":{"x":116.4,"y":39.9}},
      {"attributes":{"OBJECTID":8},"geometry":{"paths":[[[0,0],[1,1]],[[2,2],[3,3]]]}},
      {"attributes":{"OBJECTID":9},"geometry":{"rings":[[[0,0],[4,0],[4,4],[0,0]]]}}
    ]})";
    const auto features = ArcGisRestSource::parseQueryResponse(response, QString(), QString());
    QCOMPARE(features.size(), 3);
    QCOMPARE(features.at(0)->id(), QStringLiteral("7"));
    QCOMPARE(features.at(0)->property(QStringLiteral("name")).toString(), QStringLiteral("A"));
    QCOMPARE(features.at(0)->geometry()->type(), GeometryType::Point);
    QCOMPARE(features.at(1)->geometry()->type(), GeometryType::MultiLineString);
    QCOMPARE(features.at(2)->geometry()->type(), GeometryType::Polygon);

    auto add = std::make_shared<Feature>(QStringLiteral("1"),
                                         std::make_shared<geom::Point>(Coordinate(1, 2)));
    add->properties().insert(QStringLiteral("name"), QStringLiteral("new"));
    const QJsonObject edits = ArcGisRestSource::buildApplyEditsBody({add}, {}, {});
    QCOMPARE(edits.value(QStringLiteral("adds")).toArray().size(), 1);
    QCOMPARE(edits.value(QStringLiteral("adds")).toArray().first().toObject()
                 .value(QStringLiteral("geometry")).toObject()
                 .value(QStringLiteral("x")).toDouble(), 1.0);
    QString err;
    QVERIFY(ArcGisRestSource::parseError(
        R"({"error":{"code":400,"message":"Invalid layer"}})", &err));
    QVERIFY(err.contains(QStringLiteral("Invalid layer")));
    QVERIFY(!ArcGisRestSource::parseError(R"({"features":[]})", &err));
}

void TestOlServiceParsers::wfsUtfGridTileJson()
{
    const Extent bbox(-10, -5, 10, 5);
    const QString url = WfsSource::getFeatureUrl(
        QStringLiteral("https://geoserver.test/wfs"), QStringLiteral("ns:roads"),
        QStringLiteral("2.0.0"), &bbox, QStringLiteral("EPSG:4326"), 500, 100);
    QCOMPARE(qv(url, QStringLiteral("SERVICE")), QStringLiteral("WFS"));
    QCOMPARE(qv(url, QStringLiteral("REQUEST")), QStringLiteral("GetFeature"));
    QCOMPARE(qv(url, QStringLiteral("TYPENAMES")), QStringLiteral("ns:roads"));
    QCOMPARE(qv(url, QStringLiteral("COUNT")), QStringLiteral("500"));
    QCOMPARE(qv(url, QStringLiteral("STARTINDEX")), QStringLiteral("100"));
    QCOMPARE(qv(url, QStringLiteral("BBOX")), QStringLiteral("-10,-5,10,5,EPSG:4326"));
    const QString url11 = WfsSource::getFeatureUrl(
        QStringLiteral("https://geoserver.test/wfs"), QStringLiteral("ns:roads"),
        QStringLiteral("1.1.0"));
    QCOMPARE(qv(url11, QStringLiteral("TYPENAME")), QStringLiteral("ns:roads"));
    QCOMPARE(qv(url11, QStringLiteral("VERSION")), QStringLiteral("1.1.0"));

    const QByteArray geo = R"({"type":"FeatureCollection","features":[
      {"type":"Feature","properties":{"name":"X"},"geometry":{"type":"Point","coordinates":[116.4,39.9]}}]})";
    const auto wfsFeatures = WfsSource::parseGeoJson(geo, QString(), QString());
    QCOMPARE(wfsFeatures.size(), 1);
    QCOMPARE(wfsFeatures.first()->property(QStringLiteral("name")).toString(), QStringLiteral("X"));

    const QByteArray gridJson = R"({"cols":2,"rows":2,"grid":" ! !","keys":["","road"],
      "data":{"road":{"name":"Main St","lanes":4}}})";
    const UtfGrid grid = UtfGrid::parse(gridJson, 256);
    QVERIFY(grid.isValid());
    QCOMPARE(grid.cols(), 2);
    QCOMPARE(grid.rows(), 2);
    QCOMPARE(grid.keyAt(0, 0), QString());
    QCOMPARE(grid.keyAt(1, 0), QStringLiteral("road"));
    QVERIFY(grid.queryAtPixel(32, 32).isEmpty());
    const QVariantMap road = grid.queryAtPixel(192, 32);
    QCOMPARE(road.value(QStringLiteral("name")).toString(), QStringLiteral("Main St"));
    QCOMPARE(road.value(QStringLiteral("lanes")).toInt(), 4);
    QVERIFY(grid.queryAtPixel(500, 10).isEmpty());
    QVERIFY(!UtfGrid::parse("{}", 256).isValid());

    const QByteArray tj = R"({"tilejson":"3.0.0","name":"Demo",
      "tiles":["https://tiles.test/{z}/{x}/{y}.png"],
      "minzoom":2,"maxzoom":12,"scheme":"tms","attribution":"© Demo",
      "bounds":[-10,-20,30,40],"vector_layers":[{"id":"roads"}]})";
    const TileJsonInfo info = parseTileJson(tj);
    QVERIFY(info.valid);
    QCOMPARE(info.name, QStringLiteral("Demo"));
    QCOMPARE(info.minzoom, 2);
    QCOMPARE(info.maxzoom, 12);
    QCOMPARE(info.attribution, QStringLiteral("© Demo"));
    QCOMPARE(info.bounds.minX, -10.0);
    QCOMPARE(info.bounds.maxY, 40.0);
    QCOMPARE(info.urlForCoord(TileCoord{1, 0, 0}),
             QStringLiteral("https://tiles.test/1/0/1.png"));
    QVERIFY(!parseTileJson("{}").valid);
}

void TestOlServiceParsers::zoomifyIiifBing()
{
    ZoomifySource zoom(1000, 500, 256);
    QVERIFY(zoom.isValid());
    QCOMPARE(zoom.maxZoom(), 2);
    QCOMPARE(zoom.zoomLevels(), 3);
    QCOMPARE(zoom.levelWidth(0), 250);
    QCOMPARE(zoom.levelWidth(2), 1000);
    QCOMPARE(zoom.gridCols(2), 4);
    QCOMPARE(zoom.gridRows(2), 2);
    QCOMPARE(zoom.tileIndex(2, 1, 1), 8);
    QCOMPARE(zoom.tileUrl(QStringLiteral("https://img.test/z"), 2, 1, 1),
             QStringLiteral("https://img.test/z/TileGroup0/8.jpg"));
    QVERIFY(zoom.tileUrl(QStringLiteral("https://img.test/z"), 2, 9, 0).isEmpty());

    const QByteArray iiifInfo = R"({"@context":"http://iiif.io/api/image/2/context.json",
      "@id":"https://iiif.test/iiif/2/img1","protocol":"http://iiif.io/api/image",
      "width":1000,"height":500,"profile":"http://iiif.io/api/image/2/level2.json"})";
    const IiifSource::Info info = IiifSource::parseInfo(iiifInfo);
    QVERIFY(info.valid);
    QCOMPARE(info.width, 1000);
    QCOMPARE(info.height, 500);
    QCOMPARE(info.id, QStringLiteral("https://iiif.test/iiif/2/img1"));
    QCOMPARE(IiifSource::imageUrl(QStringLiteral("https://iiif.test/iiif/2/img1"),
                                  QStringLiteral("full"), QStringLiteral("max"), 0.0),
             QStringLiteral("https://iiif.test/iiif/2/img1/full/max/0/default.jpg"));
    const QString tile = IiifSource::tileUrl(QStringLiteral("https://iiif.test/iiif/2/img1"),
                                             1000, 500, TileCoord{0, 0, 0}, 256);
    QVERIFY(tile.endsWith(QStringLiteral("/0,0,1000,500/1000,500/0/default.jpg")));
    const QString tile2 = IiifSource::tileUrl(QStringLiteral("https://iiif.test/iiif/2/img1"),
                                              1000, 500, TileCoord{2, 1, 0}, 256);
    QVERIFY(tile2.contains(QStringLiteral("/256,0,256,256/256,256/0/default.jpg")));
    QVERIFY(IiifSource::tileUrl(QString(), 1000, 500, TileCoord{0, 0, 0}).isEmpty());

    QCOMPARE(BingMaps::quadkey(3, 5, 3), QStringLiteral("213"));
    QCOMPARE(BingMaps::quadkey(0, 0, 1), QStringLiteral("0"));
    QCOMPARE(BingMaps::tileUrl(QStringLiteral("A"), 3, 5, 3, QStringLiteral("KEY")),
             QStringLiteral("https://ecn.t3.tiles.virtualearth.net/tiles/A213.jpeg?key=KEY"));
    const QByteArray bingMeta = R"({"resourceSets":[{"resources":[{"bbox":[south,west,north,east]}]}]})";
    Q_UNUSED(bingMeta);
    const QByteArray meta2 = R"({"resourceSets":[{"resources":[{"bbox":[30,100,40,120]}]}]})";
    const Extent bounds = BingMaps::imageryBounds(meta2);
    QCOMPARE(bounds.minX, 100.0);
    QCOMPARE(bounds.minY, 30.0);
    QCOMPARE(bounds.maxX, 120.0);
    QCOMPARE(bounds.maxY, 40.0);
}

void TestOlServiceParsers::pmTilesMinimalFixture()
{
    QCOMPARE(PmTilesReader::tileId(0, 0, 0), quint64(0));
    QVERIFY(PmTilesReader::tileId(1, 0, 0) > 0);
    QVERIFY(PmTilesReader::tileId(2, 0, 0) > PmTilesReader::tileId(1, 0, 0));

    // Root directory: 1 entry {idDelta=0, runLen=1, length=4, offset+1=1}
    QByteArray root;
    root.append(char(1)).append(char(0)).append(char(1)).append(char(4)).append(char(1));
    const quint64 rootOff = 127;
    const quint64 rootLen = root.size();
    const quint64 metaOff = rootOff + rootLen;
    const quint64 tileOff = metaOff; // no metadata
    const QByteArray tileData = QByteArrayLiteral("TEST");
    QByteArray header = QByteArrayLiteral("PMTiles");
    header.append(char(3)); // version
    appendBE64(header, rootOff);
    appendBE64(header, rootLen);
    appendBE64(header, metaOff);
    appendBE64(header, 0); // metadata len
    appendBE64(header, 0); // leaf offset
    appendBE64(header, 0); // leaf len
    appendBE64(header, tileOff);
    appendBE64(header, tileData.size());
    appendBE64(header, 1); // addressed tiles
    appendBE64(header, 1); // tile entries
    appendBE64(header, 1); // tile contents
    header.append(char(0)); // clustered
    header.append(char(0)); // internal compression none
    header.append(char(0)); // tile compression none
    header.append(char(1)); // tile type mvt
    header.append(char(0)); // min zoom
    header.append(char(0)); // max zoom
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(-1800000000)));
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(-850000000)));
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(1800000000)));
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(850000000)));
    header.append(char(0));
    appendBE32(header, 0);
    appendBE32(header, 0);
    QCOMPARE(header.size(), 127);

    const QByteArray fileBytes = header + root + tileData;
    const PmTilesReader::Header h = PmTilesReader::parseHeader(header);
    QVERIFY(h.valid);
    QCOMPARE(h.version, 3);
    QVERIFY(std::abs(h.minLon + 180.0) < 1e-6);
    QVERIFY(std::abs(h.maxLat - 85.0) < 1e-6);
    QCOMPARE(PmTilesReader::parseHeader("PMTiles\x03").valid, false);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.path() + QStringLiteral("/mini.pmtiles");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(fileBytes);
    f.close();
    bool ok = false;
    QCOMPARE(PmTilesReader::readHeader(path, &ok).valid, true);
    QVERIFY(ok);
    QString error;
    PmTilesReader::Header outH;
    const QByteArray tile = PmTilesReader::readTile(path, TileCoord{0, 0, 0}, &outH, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(tile, QByteArrayLiteral("TEST"));
    QVERIFY(!outH.valid == false);
    error.clear();
    const QByteArray missing = PmTilesReader::readTile(path, TileCoord{2, 1, 1}, nullptr, &error);
    QVERIFY(missing.isEmpty());
    QVERIFY(!error.isEmpty());
    QVERIFY(PmTilesReader::readTile(dir.path() + QStringLiteral("/nope"), TileCoord{0,0,0}).isEmpty());
}

QTEST_MAIN(TestOlServiceParsers)
#include "test_ol_service_parsers.moc"
