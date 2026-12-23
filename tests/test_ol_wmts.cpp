#include "maplite/core/Projection.h"
#include "maplite/source/TileWMTSSource.h"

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
    for (const auto& item : q.queryItems(QUrl::FullyDecoded)) {
        if (item.first.compare(key, Qt::CaseInsensitive) == 0) return item.second;
    }
    return {};
}
} // namespace

class TestOlWmts : public QObject {
    Q_OBJECT
private slots:
    void capabilitiesAndUrls();
};

void TestOlWmts::capabilitiesAndUrls()
{
    const QByteArray xml = R"(<?xml version="1.0"?>
<Capabilities xmlns="http://www.opengis.net/wmts/1.0" xmlns:ows="http://www.opengis.net/ows/1.1" version="1.0.0">
  <Contents>
    <Layer>
      <ows:Identifier>base</ows:Identifier>
      <ows:Title>Base Map</ows:Title>
      <Style isDefault="true"><ows:Identifier>default</ows:Identifier></Style>
      <Style><ows:Identifier>night</ows:Identifier></Style>
      <Format>image/png</Format>
      <Format>image/jpeg</Format>
      <Dimension><ows:Identifier>Time</ows:Identifier><Default>2026-01-01</Default></Dimension>
      <TileMatrixSetLink><TileMatrixSet>WebMercatorQuad</TileMatrixSet></TileMatrixSetLink>
    </Layer>
    <TileMatrixSet>
      <ows:Identifier>WebMercatorQuad</ows:Identifier>
      <ows:SupportedCRS>urn:ogc:def:crs:EPSG::3857</ows:SupportedCRS>
      <TileMatrix>
        <ows:Identifier>0</ows:Identifier>
        <ScaleDenominator>559082264.0287178</ScaleDenominator>
        <TopLeftCorner>-20037508.3427892 20037508.3427892</TopLeftCorner>
        <TileWidth>256</TileWidth><TileHeight>256</TileHeight>
        <MatrixWidth>1</MatrixWidth><MatrixHeight>1</MatrixHeight>
      </TileMatrix>
      <TileMatrix>
        <ows:Identifier>1</ows:Identifier>
        <ScaleDenominator>279541132.0143589</ScaleDenominator>
        <TopLeftCorner>-20037508.3427892 20037508.3427892</TopLeftCorner>
        <TileWidth>256</TileWidth><TileHeight>256</TileHeight>
        <MatrixWidth>2</MatrixWidth><MatrixHeight>2</MatrixHeight>
      </TileMatrix>
    </TileMatrixSet>
  </Contents>
</Capabilities>)";
    TileWMTSSource src;
    QVERIFY(src.loadCapabilitiesXml(xml));
    const WmtsCapabilities caps = src.capabilities();
    QCOMPARE(caps.version, QStringLiteral("1.0.0"));
    QCOMPARE(caps.layers.size(), 1);
    QCOMPARE(caps.layers.first().identifier, QStringLiteral("base"));
    QCOMPARE(caps.layers.first().title, QStringLiteral("Base Map"));
    QVERIFY(caps.layers.first().formats.contains(QStringLiteral("image/png")));
    QCOMPARE(caps.layers.first().defaultStyle, QStringLiteral("default"));
    QVERIFY(caps.layers.first().styles.contains(QStringLiteral("night")));
    QVERIFY(caps.layers.first().tileMatrixSetLinks.contains(QStringLiteral("WebMercatorQuad")));
    QCOMPARE(caps.layers.first().dimensions.value(QStringLiteral("Time")).toString(),
             QStringLiteral("2026-01-01"));
    QVERIFY(!caps.tileMatrixSetList.isEmpty());
    const WmtsTileMatrixSet& tms = caps.tileMatrixSetList.first();
    QCOMPARE(tms.identifier, QStringLiteral("WebMercatorQuad"));
    QCOMPARE(tms.matrices.size(), 2);
    QVERIFY(std::abs(tms.matrices.first().scaleDenominator - 559082264.0287178) < 1e-6);
    QCOMPARE(tms.matrices.first().tileWidth, 256.0);
    QCOMPARE(tms.matrices.at(1).matrixWidth, 2);

    const TileGrid grid = TileWMTSSource::tileGridFor(tms);
    QCOMPARE(grid.tileSize(), 256);
    QCOMPARE(grid.resolutions().size(), 2);
    QVERIFY(std::abs(grid.resolution(0) - 559082264.0287178 * 0.00028) < 1e-3);
    const TileCoord tc = TileWMTSSource::coordinateToTile(tms, 1, Coordinate(-10018754.0, 10018754.0));
    QCOMPARE(tc.z, 1);
    QCOMPARE(tc.x, 0);
    QCOMPARE(tc.y, 0);

    src.setUrl(QStringLiteral("https://example.test/wmts?key=abc"));
    const QString kvp = src.getKvpTileUrl(QStringLiteral("base"), QStringLiteral("default"),
                                          QStringLiteral("image/png"), QStringLiteral("WebMercatorQuad"),
                                          TileCoord{1, 1, 0},
                                          {{QStringLiteral("Time"), QStringLiteral("2026-02-02")}});
    QCOMPARE(qv(kvp, QStringLiteral("SERVICE")), QStringLiteral("WMTS"));
    QCOMPARE(qv(kvp, QStringLiteral("REQUEST")), QStringLiteral("GetTile"));
    QCOMPARE(qv(kvp, QStringLiteral("LAYER")), QStringLiteral("base"));
    QCOMPARE(qv(kvp, QStringLiteral("STYLE")), QStringLiteral("default"));
    QCOMPARE(qv(kvp, QStringLiteral("FORMAT")), QStringLiteral("image/png"));
    QCOMPARE(qv(kvp, QStringLiteral("TILEMATRIXSET")), QStringLiteral("WebMercatorQuad"));
    QCOMPARE(qv(kvp, QStringLiteral("TILEMATRIX")), QStringLiteral("1"));
    QCOMPARE(qv(kvp, QStringLiteral("TILECOL")), QStringLiteral("1"));
    QCOMPARE(qv(kvp, QStringLiteral("TILEROW")), QStringLiteral("0"));
    QCOMPARE(qv(kvp, QStringLiteral("TIME")), QStringLiteral("2026-02-02"));
    QVERIFY(kvp.contains(QStringLiteral("key=abc")));

    WmtsCapabilities restCaps = caps;
    restCaps.resourceUrlTemplate = QStringLiteral(
        "https://example.test/wmts/{Layer}/{Style}/{TileMatrixSet}/{TileMatrix}/{TileRow}/{TileCol}.{Format}");
    TileWMTSSource rest;
    rest.setCapabilities(restCaps);
    const QString restUrl = rest.getRestTileUrl(QStringLiteral("base"), QStringLiteral("night"),
                                                QStringLiteral("image/png"),
                                                QStringLiteral("WebMercatorQuad"),
                                                QStringLiteral("1"), 0, 1);
    QCOMPARE(restUrl, QStringLiteral(
                 "https://example.test/wmts/base/night/WebMercatorQuad/1/0/1.png"));

    TileWMTSSource empty;
    QVERIFY(!empty.loadCapabilitiesXml("<bad"));
    QVERIFY(empty.getKvpTileUrl(QStringLiteral("x"), {}, {}, {}, TileCoord{}, {}).isEmpty());
}

QTEST_MAIN(TestOlWmts)
#include "test_ol_wmts.moc"
