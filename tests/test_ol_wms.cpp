#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/TileWMSSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QBuffer>
#include <QImage>
#include <QUrl>
#include <QUrlQuery>
#include <QtTest>

using namespace maplite;
using namespace maplite::source;

namespace {
QByteArray tinyPng()
{
    QImage img(4, 4, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return bytes;
}

QString queryValue(const QString& url, const QString& key)
{
    const QUrlQuery q{QUrl(url)};
    for (const auto& item : q.queryItems(QUrl::FullyDecoded)) {
        if (item.first.compare(key, Qt::CaseInsensitive) == 0) {
            return item.second;
        }
    }
    return QString();
}
} // namespace

class TestOlWms : public QObject {
    Q_OBJECT
private slots:
    void urlsAndCapabilities();
    void wmsLayerRequestUsesWmsUrlBuilder();
};

void TestOlWms::urlsAndCapabilities()
{
    TileWMSSource wms;
    wms.setUrl(QStringLiteral("https://example.test/wms?token=abc"));
    QVariantMap params;
    params.insert(QStringLiteral("layers"), QStringLiteral("roads,water"));
    params.insert(QStringLiteral("styles"), QStringLiteral("line"));
    params.insert(QStringLiteral("version"), QStringLiteral("1.3.0"));
    params.insert(QStringLiteral("TIME"), QStringLiteral("2026-01-01"));
    wms.setParams(params);
    const auto merc = proj::ProjectionRegistry::instance().get(QStringLiteral("EPSG:3857"));
    const QString tileUrl = wms.getTileUrl(TileCoord{2, 1, 1}, merc, 256);
    QVERIFY(tileUrl.contains(QStringLiteral("token=abc")));
    QCOMPARE(queryValue(tileUrl, QStringLiteral("SERVICE")), QStringLiteral("WMS"));
    QCOMPARE(queryValue(tileUrl, QStringLiteral("REQUEST")), QStringLiteral("GetMap"));
    QCOMPARE(queryValue(tileUrl, QStringLiteral("VERSION")), QStringLiteral("1.3.0"));
    QCOMPARE(queryValue(tileUrl, QStringLiteral("LAYERS")), QStringLiteral("roads,water"));
    QCOMPARE(queryValue(tileUrl, QStringLiteral("CRS")), QStringLiteral("EPSG:3857"));
    QCOMPARE(queryValue(tileUrl, QStringLiteral("TIME")), QStringLiteral("2026-01-01"));
    QVERIFY(queryValue(tileUrl, QStringLiteral("BBOX")).split(QLatin1Char(',')).size() == 4);

    // 1.3.0 EPSG:4326 axis order flips BBOX to lat,lon,lat,lon.
    const auto geo = proj::ProjectionRegistry::instance().get(QStringLiteral("EPSG:4326"));
    const QString geoUrl = wms.getTileUrl(TileCoord{2, 1, 0}, geo, 256);
    const QStringList bbox = queryValue(geoUrl, QStringLiteral("BBOX")).split(QLatin1Char(','));
    QCOMPARE(bbox.size(), 4);
    QVERIFY(bbox.at(0).toDouble() < bbox.at(2).toDouble());
    QVERIFY(bbox.at(1).toDouble() < bbox.at(3).toDouble());
    QVERIFY(std::abs(bbox.at(0).toDouble()) <= 90.0);
    QVERIFY(std::abs(bbox.at(2).toDouble()) <= 90.0);
    QVERIFY(std::abs(bbox.at(1).toDouble()) >= 90.0);

    // Single image WMS + extra time parameter.
    const QString single = wms.getGetMapUrl(Extent(-1000, -500, 1000, 500), 640, 480,
                                            QStringLiteral("EPSG:3857"),
                                            {{QStringLiteral("TIME"), QStringLiteral("2026-02-02")}});
    QCOMPARE(queryValue(single, QStringLiteral("WIDTH")), QStringLiteral("640"));
    QCOMPARE(queryValue(single, QStringLiteral("HEIGHT")), QStringLiteral("480"));
    QCOMPARE(queryValue(single, QStringLiteral("TIME")), QStringLiteral("2026-02-02"));
    QVERIFY(queryValue(single, QStringLiteral("BBOX")).startsWith(QStringLiteral("-1000,-500,1000,500")));
    QVERIFY(wms.getGetMapUrl(Extent(), 640, 480, QStringLiteral("EPSG:3857")).isEmpty());

    const QString legend = wms.getLegendGraphicUrl(QStringLiteral("roads"), QStringLiteral("line"));
    QCOMPARE(queryValue(legend, QStringLiteral("REQUEST")), QStringLiteral("GetLegendGraphic"));
    QCOMPARE(queryValue(legend, QStringLiteral("LAYER")), QStringLiteral("roads"));
    QCOMPARE(queryValue(legend, QStringLiteral("STYLE")), QStringLiteral("line"));
    QCOMPARE(queryValue(legend, QStringLiteral("FORMAT")), QStringLiteral("image/png"));

    const QByteArray capsXml = R"(<?xml version="1.0"?>
<WMS_Capabilities version="1.3.0">
  <Capability>
    <Layer>
      <Title>Root</Title>
      <CRS>EPSG:3857</CRS>
      <CRS>EPSG:4326</CRS>
      <EX_GeographicBoundingBox>
        <westBoundLongitude>-180</westBoundLongitude>
        <eastBoundLongitude>180</eastBoundLongitude>
        <southBoundLatitude>-90</southBoundLatitude>
        <northBoundLatitude>90</northBoundLatitude>
      </EX_GeographicBoundingBox>
      <Layer>
        <Name>roads</Name>
        <Title>Road Network</Title>
        <Abstract>All roads</Abstract>
        <CRS>EPSG:3857</CRS>
        <Format>image/png</Format>
        <Format>image/svg+xml</Format>
        <Style><Name>line</Name><Title>Line</Title></Style>
        <Style><Name>dashed</Name><Title>Dashed</Title></Style>
      </Layer>
    </Layer>
  </Capability>
</WMS_Capabilities>)";
    const WmsCapabilities caps = TileWMSSource::parseCapabilities(capsXml);
    QCOMPARE(caps.version, QStringLiteral("1.3.0"));
    QVERIFY(caps.layers.size() >= 2);
    bool foundRoads = false;
    for (const WmsLayerInfo& li : caps.layers) {
        if (li.name == QStringLiteral("roads")) {
            foundRoads = true;
            QCOMPARE(li.title, QStringLiteral("Road Network"));
            QCOMPARE(li.abstractText, QStringLiteral("All roads"));
            QVERIFY(li.crs.contains(QStringLiteral("EPSG:3857")));
            QVERIFY(li.formats.contains(QStringLiteral("image/png")));
            QVERIFY(li.styles.contains(QStringLiteral("line")));
            QVERIFY(li.styles.contains(QStringLiteral("dashed")));
        }
    }
    QVERIFY(foundRoads);
    QVERIFY(TileWMSSource::parseCapabilities("<broken").layers.isEmpty());
}

void TestOlWms::wmsLayerRequestUsesWmsUrlBuilder()
{
    qt::MapWidget w;
    const QString id = w.addWmsLayer(
        QStringLiteral("https://example.test/wms"),
        {{QStringLiteral("LAYERS"), QStringLiteral("roads")},
         {QStringLiteral("STYLES"), QString()},
         {QStringLiteral("VERSION"), QStringLiteral("1.1.1")},
         {QStringLiteral("FORMAT"), QStringLiteral("image/png")}},
        0.7, QStringLiteral("wms-test"));
    QCOMPARE(id, QStringLiteral("wms-test"));
    auto layer = std::dynamic_pointer_cast<layer::TileLayer>(w.map()->layerById(id));
    QVERIFY(layer != nullptr);
    QVERIFY(std::abs(layer->opacity() - 0.7) < 1e-9);
    auto* src = layer->source();
    QVERIFY(src != nullptr);
    QVERIFY(src->hasTileUrlBuilder());
    src->setDiskCacheEnabled(false);
    src->setMemoryCacheCapacity(8);
    QString captured;
    src->setTileLoadFunction([&](const TileCoord&, const QString& url, TileLoadCallback cb) {
        captured = url;
        cb(tinyPng(), QString());
    });
    src->requestTile(TileCoord{2, 1, 1});
    QTRY_VERIFY(!captured.isEmpty());
    QCOMPARE(queryValue(captured, QStringLiteral("LAYER")), QString()); // WMS param is LAYERS
    QCOMPARE(queryValue(captured, QStringLiteral("LAYERS")), QStringLiteral("roads"));
    QCOMPARE(queryValue(captured, QStringLiteral("VERSION")), QStringLiteral("1.1.1"));
    QCOMPARE(queryValue(captured, QStringLiteral("SRS")), QStringLiteral("EPSG:3857"));
    QTRY_VERIFY(!src->getMemoryCachedTile(TileCoord{2, 1, 1}).isNull());

    QVERIFY(w.addWmsLayer(QString(), {}).isEmpty());
}

QTEST_MAIN(TestOlWms)
#include "test_ol_wms.moc"
