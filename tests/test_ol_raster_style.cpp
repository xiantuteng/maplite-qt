#include "maplite/core/Coordinate.h"
#include "maplite/style/RasterStyle.h"

#include <QImage>
#include <QJsonObject>
#include <QtTest>
#include <cmath>
#include <limits>

using namespace maplite;
using namespace maplite::style;

class TestOlRasterStyle : public QObject {
    Q_OBJECT
private slots:
    void colorRampAndStretchApply();
    void styleJsonRoundTrip();
    void dataTileSamplingAndImage();
};

void TestOlRasterStyle::colorRampAndStretchApply()
{
    RasterStyle st;
    st.setColorRamp({{0.0, QColor(0, 0, 255)}, {255.0, QColor(255, 0, 0)}});
    RasterStats stats;
    stats.min = 0.0;
    stats.max = 255.0;
    QCOMPARE(st.mapValue(0.0, stats), QColor(0, 0, 255));
    QCOMPARE(st.mapValue(255.0, stats), QColor(255, 0, 0));
    const QColor mid = st.mapValue(127.5, stats);
    QVERIFY(std::abs(mid.red() - mid.blue()) <= 1);

    QImage gray(256, 1, QImage::Format_ARGB32);
    for (int x = 0; x < 256; ++x) {
        gray.setPixelColor(x, 0, QColor(x, x, x));
    }
    const QImage mapped = st.apply(gray);
    QCOMPARE(mapped.size(), QSize(256, 1));
    const QColor left = mapped.pixelColor(0, 0);
    const QColor right = mapped.pixelColor(255, 0);
    QVERIFY(left.blue() > 200 && left.red() < 50);
    QVERIFY(right.red() > 200 && right.blue() < 50);

    // Explicit range stretch: values above 100 all map to ramp high end.
    RasterStyle stretched;
    stretched.setColorRamp({{0.0, QColor(0, 0, 0)}, {100.0, QColor(255, 255, 255)}});
    stretched.setMinMax(0.0, 100.0);
    const QImage stretchedImg = stretched.apply(gray);
    QCOMPARE(stretchedImg.pixelColor(50, 0).red(), 128);
    QCOMPARE(stretchedImg.pixelColor(200, 0).red(), 255);

    // Brightness / contrast / invert / opacity.
    RasterStyle adj;
    adj.setInvert(true);
    adj.setOpacity(0.5);
    adj.setMinMax(0.0, 255.0);
    QImage white(2, 2, QImage::Format_ARGB32);
    white.fill(Qt::white);
    const QImage inv = adj.apply(white);
    const QColor c = inv.pixelColor(0, 0);
    QCOMPARE(c.red(), 0);
    QVERIFY(std::abs(c.alpha() - 128) <= 1);

    RasterStyle bright;
    bright.setMinMax(0.0, 255.0);
    bright.setBrightness(0.5);
    const QColor brightened = bright.apply(QImage(1, 1, QImage::Format_ARGB32)).isNull()
        ? QColor() : bright.apply(white).pixelColor(0, 0);
    QVERIFY(brightened.red() > 200);

    // NoData transparency.
    RasterStyle nodata;
    nodata.setNodata(42.0, true);
    const QImage nd = nodata.apply(gray);
    QCOMPARE(nd.pixelColor(42, 0).alpha(), 0);
    QVERIFY(nd.pixelColor(41, 0).alpha() > 0);

    // Stats and standard deviation stretch.
    QVector<float> values = {1, 2, 3, 4, 5, 100};
    const RasterStats s = RasterStyle::computeStats(values, 0.0);
    QCOMPARE(s.min, 1.0);
    QCOMPARE(s.max, 100.0);
    QVERIFY(std::abs(s.mean - 115.0 / 6.0) < 1e-6);
    QVERIFY(s.stdDev > 0.0);
    QVERIFY(s.percentileLow >= 1.0 && s.percentileHigh <= 100.0);
    QVERIFY(RasterStyle::computeStats({}, 2.0).max == 0.0);
}

void TestOlRasterStyle::styleJsonRoundTrip()
{
    RasterStyle st;
    st.setColorRamp({{0.0, QColor(0, 0, 255, 255)}, {100.0, QColor(255, 0, 0, 200)}});
    st.setStretchMode(RasterStyle::StretchMode::StdDev);
    st.setStdDevCount(1.5);
    st.setBandSource(RasterStyle::BandSource::Blue);
    st.setBrightness(0.2);
    st.setContrast(0.3);
    st.setGamma(1.4);
    st.setInvert(true);
    st.setOpacity(0.75);
    st.setNodata(-9999.0, true);
    const QJsonObject json = st.toJson();
    const RasterStyle back = RasterStyle::fromJson(json);
    QCOMPARE(back.colorRamp().size(), 2);
    QCOMPARE(back.colorRamp().first().color, QColor(0, 0, 255, 255));
    QCOMPARE(back.stretchMode(), RasterStyle::StretchMode::StdDev);
    QVERIFY(std::abs(back.stdDevCount() - 1.5) < 1e-9);
    QCOMPARE(back.bandSource(), RasterStyle::BandSource::Blue);
    QVERIFY(std::abs(back.brightness() - 0.2) < 1e-9);
    QVERIFY(std::abs(back.contrast() - 0.3) < 1e-9);
    QVERIFY(std::abs(back.gamma() - 1.4) < 1e-9);
    QVERIFY(back.invert());
    QVERIFY(std::abs(back.opacity() - 0.75) < 1e-9);
    QVERIFY(back.nodataEnabled());
    QVERIFY(std::abs(back.nodataValue() + 9999.0) < 1e-9);
}

void TestOlRasterStyle::dataTileSamplingAndImage()
{
    DataTile tile;
    tile.width = 4;
    tile.height = 2;
    tile.bands = 2;
    tile.extent = Extent(0.0, 0.0, 4.0, 2.0);
    tile.values.resize(4 * 2 * 2);
    for (int band = 0; band < 2; ++band) {
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 4; ++x) {
                tile.setAt(band, x, y, band == 0 ? static_cast<float>(y * 10 + x)
                                                 : static_cast<float>(100 + y * 10 + x));
            }
        }
    }
    QVERIFY(tile.isValid());
    float v = 0.0f;
    QVERIFY(tile.sample(Coordinate(1.5, 0.5), 0, &v));
    QCOMPARE(v, 11.0f); // x=1, y=1 -> 10+1
    QVERIFY(tile.sample(Coordinate(1.5, 0.5), 1, &v));
    QCOMPARE(v, 111.0f);
    QVERIFY(!tile.sample(Coordinate(-1.0, 0.0), 0, &v));
    QVERIFY(!tile.sample(Coordinate(10.0, 0.0), 0, &v));
    tile.setAt(0, 2, 0, std::numeric_limits<float>::quiet_NaN());
    QVERIFY(!tile.sample(Coordinate(2.5, 1.5), 0, &v));
    const QImage img = tile.toImage();
    QCOMPARE(img.size(), QSize(4, 2));
    QVERIFY(img.pixelColor(0, 0).alpha() > 0);
    QCOMPARE(img.pixelColor(2, 0).alpha(), 0); // NaN pixel transparent
}

QTEST_MAIN(TestOlRasterStyle)
#include "test_ol_raster_style.moc"
