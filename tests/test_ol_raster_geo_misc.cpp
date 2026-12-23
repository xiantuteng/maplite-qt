#include "maplite/core/Map.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/ImageryServices.h"
#include "maplite/source/ZarrArray.h"
#include "maplite/style/RasterStyle.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include <QtTest>
#include <cmath>
#include <cstring>

using namespace maplite;
using namespace maplite::style;
using namespace maplite::source;
using namespace maplite::qt;

namespace {
QString qv(const QString& url, const QString& key)
{
    const QUrlQuery q{QUrl(url)};
    for (const auto& it : q.queryItems(QUrl::FullyDecoded)) {
        if (it.first.compare(key, Qt::CaseInsensitive) == 0) return it.second;
    }
    return {};
}

DataTile makeTile(int w, int h, int bands, std::function<float(int, int, int)> fn)
{
    DataTile t;
    t.width = w;
    t.height = h;
    t.bands = bands;
    t.values.resize(w * h * bands);
    for (int b = 0; b < bands; ++b)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                t.setAt(b, x, y, fn(b, x, y));
    return t;
}
} // namespace

class TestOlRasterGeoMisc : public QObject {
    Q_OBJECT
private slots:
    void stacSentinelTimeSeries();
    void rasterOps();
    void hillshadeFlood();
    void zarrArray();
    void accessibilitySummary();
};

void TestOlRasterGeoMisc::stacSentinelTimeSeries()
{
    const QString search = StacClient::searchUrl(
        QStringLiteral("https://stac.example/v1/"), Extent(100, 20, 110, 30),
        QStringLiteral("2026-01-01T00:00:00Z"), QStringLiteral("2026-01-31T23:59:59Z"),
        {QStringLiteral("sentinel-2-l2a")}, 5);
    QVERIFY(search.contains(QStringLiteral("/search")));
    QCOMPARE(qv(search, QStringLiteral("bbox")), QStringLiteral("100,20,110,30"));
    QVERIFY(qv(search, QStringLiteral("datetime")).contains(QLatin1Char('/')));
    QCOMPARE(qv(search, QStringLiteral("collections")), QStringLiteral("sentinel-2-l2a"));
    QCOMPARE(qv(search, QStringLiteral("limit")), QStringLiteral("5"));

    const QByteArray stacJson = R"({"type":"FeatureCollection","features":[
      {"id":"S2A_1","collection":"sentinel-2-l2a","bbox":[100,20,110,30],
       "properties":{"datetime":"2026-01-05T10:00:00Z","eo:cloud_cover":12.5},
       "assets":{"visual":{"href":"https://data.example/S2A_1/visual.tif"},
                 "B04":{"href":"https://data.example/S2A_1/B04.tif"}}},
      {"id":"S2A_2","bbox":[101,21,109,29],"properties":{"datetime":"2026-01-15T10:00:00Z"}}
    ]})";
    const auto items = StacClient::parseSearch(stacJson);
    QCOMPARE(items.size(), 2);
    QCOMPARE(items.first().id, QStringLiteral("S2A_1"));
    QCOMPARE(items.first().bbox.minX, 100.0);
    QCOMPARE(items.first().datetime.date(), QDate(2026, 1, 5));
    QCOMPARE(StacClient::assetHref(items.first(), QStringLiteral("visual")),
             QStringLiteral("https://data.example/S2A_1/visual.tif"));
    QVERIFY(StacClient::assetHref(items.first(), QStringLiteral("missing")).isEmpty());
    QVERIFY(StacClient::parseSearch("bad").isEmpty());

    QCOMPARE(SentinelHubClient::processUrl(QStringLiteral("https://services.sentinel-hub.com/")),
             QStringLiteral("https://services.sentinel-hub.com/api/v1/process"));
    const QByteArray body = SentinelHubClient::buildProcessBody(
        Extent(100, 20, 110, 30), 512, 256, QStringLiteral("//VERSION=3\nreturn [0];"),
        QStringLiteral("2026-01-01"), QStringLiteral("2026-01-31"),
        QStringLiteral("sentinel-2-l2a"), QStringLiteral("image/png"));
    const QJsonObject obj = QJsonDocument::fromJson(body).object();
    QVERIFY(obj.value(QStringLiteral("evalscript")).toString().contains(QStringLiteral("VERSION=3")));
    QCOMPARE(obj.value(QStringLiteral("output")).toObject().value(QStringLiteral("width")).toInt(), 512);
    const QJsonObject inputData = obj.value(QStringLiteral("input")).toObject()
        .value(QStringLiteral("data")).toArray().first().toObject();
    QCOMPARE(inputData.value(QStringLiteral("type")).toString(), QStringLiteral("sentinel-2-l2a"));
    QCOMPARE(inputData.value(QStringLiteral("dataFilter")).toObject()
                 .value(QStringLiteral("timeRange")).toObject()
                 .value(QStringLiteral("from")).toString(), QStringLiteral("2026-01-01"));
    const auto headers = SentinelHubClient::authHeaders(QByteArrayLiteral("TOKEN"));
    QCOMPARE(headers.size(), 1);
    QVERIFY(headers.first().second.contains("Bearer TOKEN"));

    const QString dated = TimeSeriesImagery::datedUrl(
        QStringLiteral("https://tiles.example/{z}/{x}/{y}.png?date={date}"), TileCoord{3, 2, 1},
        QDate(2026, 3, 15));
    QVERIFY(dated.contains(QStringLiteral("/3/2/1.png")));
    QVERIFY(dated.contains(QStringLiteral("2026-03-15")));

    QImage a(2, 2, QImage::Format_ARGB32); a.fill(QColor(50, 60, 70, 255));
    QImage b(2, 2, QImage::Format_ARGB32); b.fill(QColor(150, 160, 170, 255));
    const QImage latest = TimeSeriesImagery::mosaic(
        {{QDateTime(QDate(2026, 1, 1), QTime(0, 0), Qt::UTC), a},
         {QDateTime(QDate(2026, 2, 1), QTime(0, 0), Qt::UTC), b}},
        TimeSeriesImagery::MosaicMode::Latest);
    QCOMPARE(latest.pixelColor(0, 0), QColor(150, 160, 170, 255));
    const QImage avg = TimeSeriesImagery::mosaic(
        {{QDateTime(QDate(2026, 1, 1), QTime(0, 0), Qt::UTC), a},
         {QDateTime(QDate(2026, 2, 1), QTime(0, 0), Qt::UTC), b}},
        TimeSeriesImagery::MosaicMode::Average);
    QCOMPARE(avg.pixelColor(0, 0).red(), 100);
}

void TestOlRasterGeoMisc::rasterOps()
{
    const DataTile a = makeTile(3, 2, 1, [](int, int x, int y) { return static_cast<float>(x + y * 10); });
    const DataTile b = makeTile(3, 2, 1, [](int, int, int) { return 2.0f; });
    QCOMPARE(RasterOps::binary(a, QStringLiteral("add"), b).at(0, 2, 1), 14.0f);
    QCOMPARE(RasterOps::binary(a, QStringLiteral("mul"), b).at(0, 2, 1), 24.0f);
    QVERIFY(!RasterOps::binary(a, QStringLiteral("bad"), b).isValid());
    QCOMPARE(RasterOps::scalar(a, QStringLiteral("sub"), 1.0).at(0, 0, 0), -1.0f);

    const DataTile scaled = RasterOps::affineTransform(a, 2.0, 2.0, 0.0, 0.0, 0.0, 6, 4);
    QCOMPARE(scaled.width, 6);
    QCOMPARE(scaled.height, 4);
    QCOMPARE(scaled.at(0, 0, 0), 0.0f);
    QCOMPARE(scaled.at(0, 5, 3), 12.0f);

    const DataTile inv = RasterOps::filter(a, QStringLiteral("invert"));
    QCOMPARE(inv.at(0, 0, 0), 12.0f);
    const DataTile bright = RasterOps::filter(a, QStringLiteral("brightness"), 5.0);
    QCOMPARE(bright.at(0, 0, 0), 5.0f);
    const DataTile blurred = RasterOps::filter(a, QStringLiteral("boxblur"), 1.0);
    QVERIFY(blurred.isValid());
    QVERIFY(blurred.at(0, 1, 0) > 0.0f);

    const DataTile fractal = RasterOps::fractal(16, 16, 42, 0.5, 3);
    QCOMPARE(fractal.width, 16);
    bool inRange = true;
    for (float v : fractal.values) if (v < 0.0f || v > 1.0f) inRange = false;
    QVERIFY(inRange);
    const DataTile fractal2 = RasterOps::fractal(16, 16, 42, 0.5, 3);
    QCOMPARE(fractal.values, fractal2.values);

    DataTile grad = makeTile(4, 4, 1, [](int, int x, int) { return static_cast<float>(x); });
    grad.extent = Extent(0, 0, 3, 3);
    const auto lines = RasterOps::contours(grad, 1.0);
    QVERIFY(lines.size() >= 3);
    for (const auto& seg : lines) QCOMPARE(seg.size(), 2);

    const DataTile region = makeTile(4, 4, 1, [](int, int x, int y) {
        if (x >= 1 && x <= 2 && y >= 1 && y <= 2) return 10.0f;
        return 0.0f;
    });
    const auto mask = RasterOps::regionGrow(region, 1, 1, 0.5);
    QCOMPARE(mask.size(), 16);
    int grown = 0;
    for (quint8 m : mask) grown += m ? 1 : 0;
    QCOMPARE(grown, 4);

    const DataTile resampled = RasterOps::resampleNearest(a, 6, 4);
    QCOMPARE(resampled.width, 6);
    QCOMPARE(resampled.at(0, 5, 3), 12.0f);
}

void TestOlRasterGeoMisc::hillshadeFlood()
{
    DataTile flat = makeTile(8, 8, 1, [](int, int, int) { return 100.0f; });
    flat.extent = Extent(0, 0, 8, 8);
    const QImage hsFlat = RasterStyle::hillshade(flat, 315.0, 45.0, 1.0);
    QCOMPARE(hsFlat.size(), QSize(8, 8));
    const QColor center = hsFlat.pixelColor(4, 4);
    QVERIFY(center.red() > 100 && center.red() < 200);
    QCOMPARE(center.red(), center.green());

    DataTile slope = makeTile(8, 8, 1, [](int, int x, int) { return static_cast<float>(x * 10); });
    slope.extent = Extent(0, 0, 8, 8);
    const QImage hsSlope = RasterStyle::hillshade(slope, 315.0, 45.0, 1.0);
    QVERIFY(hsSlope.pixelColor(4, 4).red() != hsFlat.pixelColor(4, 4).red());

    DataTile dem = makeTile(6, 2, 1, [](int, int x, int) { return static_cast<float>(x * 10); });
    dem.extent = Extent(0, 0, 6, 2);
    const QImage flood = RasterStyle::flood(dem, 25.0, QColor(0, 80, 255), false);
    QCOMPARE(flood.pixelColor(0, 0), QColor(0, 80, 255));
    QCOMPARE(flood.pixelColor(2, 0), QColor(0, 80, 255));
    QVERIFY(flood.pixelColor(5, 0).blue() < 200);
    QVERIFY(flood.pixelColor(5, 0).red() > 80);
    QVERIFY(RasterStyle::hillshade(DataTile(), 315, 45).isNull());
}

void TestOlRasterGeoMisc::zarrArray()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString arrDir = dir.path() + QStringLiteral("/cube.zarr");
    QVERIFY(QDir().mkpath(arrDir));
    QFile za(arrDir + QStringLiteral("/.zarray"));
    QVERIFY(za.open(QIODevice::WriteOnly));
    za.write(R"({"zarr_format":2,"shape":[2,2,2],"chunks":[2,2,2],"dtype":"<f4",
                 "compressor":null,"fill_value":-9999.0,"order":"C","filters":null})");
    za.close();
    QFile zattrs(arrDir + QStringLiteral("/.zattrs"));
    QVERIFY(zattrs.open(QIODevice::WriteOnly));
    zattrs.write(R"({"_ARRAY_DIMENSIONS":["time","y","x"],"units":"index"})");
    zattrs.close();
    QFile chunk(arrDir + QStringLiteral("/0.0.0"));
    QVERIFY(chunk.open(QIODevice::WriteOnly));
    QByteArray rawChunk;
    rawChunk.resize(8 * 4);
    for (int i = 1; i <= 8; ++i) {
        const float f = static_cast<float>(i);
        std::memcpy(rawChunk.data() + (i - 1) * 4, &f, 4);
    }
    chunk.write(rawChunk);
    chunk.close();
    QCOMPARE(QFileInfo(chunk).size(), 32);

    ZarrArray arr = ZarrArray::open(arrDir);
    QVERIFY2(arr.isValid(), qPrintable(arr.error()));
    QCOMPARE(arr.shape(), QVector<int>({2, 2, 2}));
    QCOMPARE(arr.chunks(), QVector<int>({2, 2, 2}));
    QCOMPARE(arr.dimensions(), QStringList({QStringLiteral("time"), QStringLiteral("y"), QStringLiteral("x")}));
    double v = 0.0;
    QVERIFY(arr.valueAt({0, 0, 0}, &v));
    QCOMPARE(v, 1.0);
    QVERIFY(arr.valueAt({1, 1, 1}, &v));
    QCOMPARE(v, 8.0);
    QVERIFY(arr.valueAt({0, 0, 1}, &v));
    QCOMPARE(v, 2.0);
    QVERIFY(!arr.valueAt({2, 0, 0}, &v));
    QVector<int> outShape;
    const QVector<double> t1 = arr.slice(0, 1, &outShape);
    QCOMPARE(outShape, QVector<int>({2, 2}));
    QCOMPARE(t1.size(), 4);
    QCOMPARE(t1.at(0), 5.0);
    QCOMPARE(t1.at(3), 8.0);
    arr.setExtent(Extent(-180, -90, 180, 90));
    const DataTile tile = arr.toDataTile(1, 0);
    QVERIFY(tile.isValid());
    QCOMPARE(tile.width, 2);
    QCOMPARE(tile.height, 2);
    QCOMPARE(tile.at(0, 1, 1), 8.0f);

    // Missing chunk returns fill value.
    QDir(arrDir).remove(QStringLiteral("0.0.0"));
    ZarrArray arr2 = ZarrArray::open(arrDir);
    QVERIFY(arr2.isValid());
    QVERIFY(arr2.valueAt({0, 0, 0}, &v));
    QCOMPARE(v, -9999.0);

    // Invalid / compressed array rejected.
    QFile bad(dir.path() + QStringLiteral("/bad/.zarray"));
    QVERIFY(QDir().mkpath(dir.path() + QStringLiteral("/bad")));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write(R"({"zarr_format":2,"shape":[2],"chunks":[2],"dtype":"<f4","compressor":{"id":"blosc"}})");
    bad.close();
    QVERIFY(!ZarrArray::open(dir.path() + QStringLiteral("/bad")).isValid());
    QVERIFY(!ZarrArray::open(dir.path() + QStringLiteral("/missing")).isValid());
}

void TestOlRasterGeoMisc::accessibilitySummary()
{
    MapWidget w;
    QVERIFY(!w.accessibleName().isEmpty());
    QVERIFY(!w.accessibleDescription().isEmpty());
    w.map()->view()->setCenter(proj::fromLonLat(116.4, 39.9));
    w.map()->view()->setZoom(10.0);
    const QString summary = w.accessibleSummary();
    QVERIFY(summary.contains(QStringLiteral("图层")));
    QVERIFY(summary.contains(QStringLiteral("缩放")));
    QVERIFY(summary.contains(QStringLiteral("116.4000")));
    w.setKeyboardNavigationEnabled(false);
    QVERIFY(!w.keyboardPanZoomEnabled());
    w.setKeyboardNavigationEnabled(true);
    QVERIFY(w.keyboardPanZoomEnabled());
    auto* btn = new QPushButton(QStringLiteral("ok"), &w);
    btn->setToolTip(QStringLiteral("辅助按钮"));
    w.addControlWidget(btn, ControlPosition::TopLeft, QStringLiteral("a11y-btn"));
    QCOMPARE(btn->accessibleName(), QStringLiteral("辅助按钮"));
}

QTEST_MAIN(TestOlRasterGeoMisc)
#include "test_ol_raster_geo_misc.moc"
