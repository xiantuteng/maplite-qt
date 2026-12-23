#include "maplite/core/Map.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/VectorTileSource.h"
#include "maplite/style/LabelDeclutter.h"
#include "maplite/style/MapboxStyle.h"
#include "maplite/style/RichText.h"

#include <QImage>
#include <QPainter>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::style;
using namespace maplite::source;

class TestOlLabelsStyle : public QObject {
    Q_OBJECT
private slots:
    void labelDeclutterer();
    void richTextParsingAndRendering();
    void mapboxStyleLayerRendering();
};

void TestOlLabelsStyle::labelDeclutterer()
{
    LabelDeclutterer d(2.0);
    QVERIFY(d.tryAdd(QRectF(0, 0, 50, 20), 1.0, QStringLiteral("a")));
    QVERIFY(!d.tryAdd(QRectF(40, 10, 50, 20), 2.0, QStringLiteral("b")));
    QVERIFY(d.collides(QRectF(51, 0, 10, 10))); // within padding 2 of a (right edge 52)
    QVERIFY(!d.collides(QRectF(60, 0, 10, 10)));
    QVERIFY(d.tryAdd(QRectF(100, 100, 50, 20), 0.5, QStringLiteral("c")));
    QCOMPARE(d.acceptedCount(), 2);
    QCOMPARE(d.rejectedCount(), 1);
    QRectF rect;
    QVERIFY(d.boundingRect(QStringLiteral("a"), &rect));
    QCOMPARE(rect, QRectF(0, 0, 50, 20));
    QVERIFY(!d.boundingRect(QStringLiteral("missing"), &rect));

    const QVector<LabelDeclutterer::Entry> entries = {
        {QRectF(0, 0, 60, 20), 1.0, QStringLiteral("low")},
        {QRectF(0, 0, 60, 20), 5.0, QStringLiteral("high")},
        {QRectF(200, 0, 60, 20), 2.0, QStringLiteral("right")}};
    const QVector<QString> kept = d.layout(entries);
    QCOMPARE(kept, QVector<QString>({QStringLiteral("high"), QStringLiteral("right")}));
    QCOMPARE(d.acceptedCount(), 2);
    d.reset();
    QCOMPARE(d.acceptedCount(), 0);
    QCOMPARE(d.rejectedCount(), 0);
}

void TestOlLabelsStyle::richTextParsingAndRendering()
{
    TextStyle base;
    base.fontSize = 16.0f;
    base.color = Qt::black;
    const QString markup = QStringLiteral(
        "<b>Bold</b> <span style=\"color:#ff0000;font-size:24px\">Red</span><br/><i>Italic</i>");
    const QVector<RichTextSpan> spans = RichText::parse(markup, base);
    bool sawBold = false, sawRed = false, sawBreak = false, sawItalic = false;
    for (const RichTextSpan& s : spans) {
        if (s.text == QStringLiteral("Bold") && s.bold) sawBold = true;
        if (s.text == QStringLiteral("Red") && s.hasColor && s.color == QColor(QStringLiteral("#ff0000"))
            && s.scale > 1.5f) sawRed = true;
        if (s.lineBreak) sawBreak = true;
        if (s.text == QStringLiteral("Italic") && s.italic) sawItalic = true;
    }
    QVERIFY(sawBold && sawRed && sawBreak && sawItalic);
    QCOMPARE(RichText::stripTags(markup), QStringLiteral("Bold Red\nItalic"));
    const QSizeF sz = RichText::measure(spans, base);
    QVERIFY(sz.width() > 50 && sz.height() > 20);

    const QImage img = RichText::renderToImage(spans, base, 260);
    QVERIFY(!img.isNull());
    int redPixels = 0, blackPixels = 0;
    for (int y = 0; y < img.height(); ++y) {
        for (int x = 0; x < img.width(); ++x) {
            const QColor c = img.pixelColor(x, y);
            if (c.alpha() > 100) {
                if (c.red() > 180 && c.green() < 80 && c.blue() < 80) ++redPixels;
                if (c.red() < 80 && c.green() < 80 && c.blue() < 80) ++blackPixels;
            }
        }
    }
    QVERIFY(redPixels > 10);
    QVERIFY(blackPixels > 10);

    // Plain text becomes a single span.
    const auto plain = RichText::parse(QStringLiteral("Hello"), base);
    QCOMPARE(plain.size(), 1);
    QCOMPARE(plain.first().text, QStringLiteral("Hello"));
}

void TestOlLabelsStyle::mapboxStyleLayerRendering()
{
    format::MvtLayer ml;
    ml.name = QStringLiteral("water");
    ml.extent = 4096;
    auto f = std::make_shared<Feature>(
        QStringLiteral("p1"), std::make_shared<geom::Point>(Coordinate(2048, 2048)));
    ml.features = {f};
    format::MvtTile tile;
    tile.layers = {ml};
    format::MvtFormat fmt;
    const QByteArray bytes = fmt.writeTile(tile, false);

    source::VectorTileSource src;
    src.setUrlTemplate(QStringLiteral("mock://mbstyle/{z}/{x}/{y}.pbf"));
    src.setDiskCacheEnabled(false);
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        cb(bytes, QString());
    });
    src.requestTile(TileCoord{0, 0, 0});
    QTRY_VERIFY(src.hasTile(TileCoord{0, 0, 0}));

    Map map;
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(0.0);
    map.setViewportSize(256, 256);
    auto vtl = std::make_shared<layer::VectorTileLayer>();
    vtl->setId(QStringLiteral("mbvt"));
    vtl->setSource(&src);
    const QByteArray styleJson = R"json({"version":8,"name":"Test",
      "layers":[{"id":"bg","type":"background","paint":{"background-color":"rgb(0, 200, 0)"}}]})json";
    QString error;
    QVERIFY(vtl->setMapboxStyleJson(styleJson, &error));
    QVERIFY(error.isEmpty());
    QVERIFY(vtl->mapboxStyle() != nullptr);
    QVERIFY(vtl->mapboxStyle()->isValid());
    const quint64 rev = vtl->styleRevision();
    QVERIFY(!vtl->setMapboxStyleJson("{bad", &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(vtl->styleRevision(), rev);
    map.addLayer(vtl);

    render::MapCamera cam;
    cam.setViewportSize(QSize(256, 256));
    cam.updateFromView(*map.view());
    QImage img(256, 256, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        render::VectorStyleRenderer::paint(p, map, cam);
    }
    const QColor center = img.pixelColor(128, 128);
    QVERIFY(center.green() > 150 && center.red() < 80);
}

QTEST_MAIN(TestOlLabelsStyle)
#include "test_ol_labels_style.moc"
