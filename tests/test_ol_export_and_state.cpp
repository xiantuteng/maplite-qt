#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"

#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::qt;

class TestOlExportAndState : public QObject {
    Q_OBJECT
private slots:
    void exportImageAndPdf();
    void exportAtScaleRestoresView();
    void stateSerializationRoundTripAndValidation();
    void urlQueryLinkAndValidation();
    void bookmarksPersistence();
};

void TestOlExportAndState::exportImageAndPdf()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MapWidget w;
    w.resize(400, 300);
    w.map()->view()->setCenter(Coordinate(0.0, 0.0));
    w.map()->view()->setZoom(2.0);
    auto pt = std::make_shared<Feature>(
        QStringLiteral("origin"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    w.demoVectorSource()->addFeature(pt);

    const QImage img = w.renderToImage(QSize(400, 300), 1.0);
    QVERIFY(!img.isNull());
    QCOMPARE(img.size(), QSize(400, 300));
    // The vector symbol at world origin should be painted at the view center.
    const QColor center = img.pixelColor(200, 150);
    QVERIFY(center.alpha() > 0);
    QVERIFY(center.red() > center.blue());

    const QImage hidpi = w.renderToImage(QSize(400, 300), 2.0);
    QVERIFY(!hidpi.isNull());
    QCOMPARE(hidpi.size(), QSize(800, 600));
    QVERIFY(hidpi.pixelColor(400, 300).alpha() > 0);

    const QString pngPath = dir.path() + QStringLiteral("/map.png");
    QVERIFY(w.exportImage(pngPath, QSize(400, 300), 1.0));
    QFile png(pngPath);
    QVERIFY(png.exists() && png.size() > 0);
    QImage loaded(pngPath);
    QCOMPARE(loaded.size(), QSize(400, 300));

    const QString pdfPath = dir.path() + QStringLiteral("/map.pdf");
    QVERIFY(w.exportPdf(pdfPath, QSizeF(100.0, 80.0)));
    QFile pdf(pdfPath);
    QVERIFY(pdf.open(QIODevice::ReadOnly));
    QVERIFY(pdf.size() > 200);
    QVERIFY(pdf.read(5).startsWith("%PDF-"));

    QVERIFY(!w.exportImage(QString(), QSize(400, 300)));
}

void TestOlExportAndState::exportAtScaleRestoresView()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const double res = MapWidget::groundResolutionForScale(10000.0, 96.0);
    QVERIFY(std::abs(res - 10000.0 * 0.0254 / 96.0) < 1e-12);

    MapWidget w;
    w.resize(300, 200);
    View* view = w.map()->view();
    view->setCenter(Coordinate(123.0, 456.0));
    view->setZoom(5.0);
    view->setRotation(0.0);
    view->setPadding(10.0, 10.0, 10.0, 10.0);

    const Extent extent(0.0, 0.0, 2000.0, 1000.0);
    const QString path = dir.path() + QStringLiteral("/scale.png");
    QVERIFY(w.exportImageAtScale(path, 10000.0, 96.0, extent, false));
    QImage img(path);
    QVERIFY(!img.isNull());
    QCOMPARE(img.width(), static_cast<int>(std::ceil(extent.width() / res)));
    QCOMPARE(img.height(), static_cast<int>(std::ceil(extent.height() / res)));

    // View state must be restored exactly after export.
    QVERIFY(std::abs(view->center().x - 123.0) < 1e-9);
    QVERIFY(std::abs(view->center().y - 456.0) < 1e-9);
    QVERIFY(std::abs(view->zoom() - 5.0) < 1e-9);
    QCOMPARE(view->paddingLeft(), 10.0);

    QVERIFY(!w.exportImageAtScale(path, 0.0, 96.0));
    QVERIFY(!w.exportImageAtScale(path, 1000.0, 0.0));
}

void TestOlExportAndState::stateSerializationRoundTripAndValidation()
{
    MapWidget w;
    w.resize(500, 400);
    View* view = w.map()->view();
    view->setMode(ViewMode::Mode3D);
    view->setCenter(proj::fromLonLat(116.4, 39.9));
    view->setZoom(10.5);
    view->setRotation(0.5);
    view->setPitch(32.0);
    view->setPadding(12.0, 14.0, 16.0, 18.0);
    auto vectors = w.map()->layerById(QStringLiteral("vectors"));
    QVERIFY(vectors != nullptr);
    vectors->setVisible(false);
    vectors->setOpacity(0.4);
    vectors->setZIndex(25);
    auto base = w.map()->layerById(QStringLiteral("basemap"));
    QVERIFY(base != nullptr);
    base->setOpacity(0.8);

    const QJsonObject state = w.saveState();
    QCOMPARE(state.value(QStringLiteral("version")).toInt(), 1);

    // Mutate everything.
    view->setMode(ViewMode::Mode2D);
    view->setCenter(Coordinate(0.0, 0.0));
    view->setZoom(2.0);
    view->setRotation(0.0);
    view->setPitch(0.0);
    view->clearPadding();
    vectors->setVisible(true);
    vectors->setOpacity(1.0);
    vectors->setZIndex(10);
    base->setOpacity(1.0);

    QString error;
    QVERIFY2(w.restoreState(state, &error), qPrintable(error));
    QCOMPARE(w.viewMode(), ViewMode::Mode3D);
    QVERIFY(std::abs(view->zoom() - 10.5) < 1e-9);
    QVERIFY(std::abs(view->rotation() - 0.5) < 1e-9);
    QVERIFY(std::abs(view->pitch() - 32.0) < 1e-9);
    QCOMPARE(view->paddingTop(), 12.0);
    QCOMPARE(view->paddingRight(), 14.0);
    QCOMPARE(view->paddingBottom(), 16.0);
    QCOMPARE(view->paddingLeft(), 18.0);
    const Coordinate ll = proj::toLonLat(view->center());
    QVERIFY(std::abs(ll.x - 116.4) < 1e-4);
    QVERIFY(std::abs(ll.y - 39.9) < 1e-4);
    QVERIFY(!vectors->visible());
    QVERIFY(std::abs(vectors->opacity() - 0.4) < 1e-9);
    QCOMPARE(vectors->zIndex(), 25);
    QVERIFY(std::abs(base->opacity() - 0.8) < 1e-9);

    // Invalid states must be rejected without mutating current state.
    const double zoomBefore = view->zoom();
    QJsonObject bad = state;
    bad.insert(QStringLiteral("zoom"), 99.0);
    error.clear();
    QVERIFY(!w.restoreState(bad, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(view->zoom(), zoomBefore);

    bad = state;
    bad.insert(QStringLiteral("center"), QJsonArray{200.0, 0.0});
    QVERIFY(!w.restoreState(bad, &error));

    bad = state;
    bad.insert(QStringLiteral("projection"), QStringLiteral("EPSG:NOPE"));
    QVERIFY(!w.restoreState(bad, &error));

    bad = state;
    bad.insert(QStringLiteral("pitchDeg"), 120.0);
    QVERIFY(!w.restoreState(bad, &error));

    QJsonArray layers = bad.value(QStringLiteral("layers")).toArray();
    bad = state;
    QJsonObject l0 = layers.at(0).toObject();
    l0.insert(QStringLiteral("opacity"), 2.0);
    layers.replace(0, l0);
    bad.insert(QStringLiteral("layers"), layers);
    QVERIFY(!w.restoreState(bad, &error));
    QVERIFY(!error.isEmpty());
}

void TestOlExportAndState::urlQueryLinkAndValidation()
{
    MapWidget w;
    View* view = w.map()->view();
    view->setCenter(proj::fromLonLat(121.4737, 31.2304));
    view->setZoom(12.25);
    view->setRotation(0.4);
    view->setPitch(25.0);
    view->setMode(ViewMode::Mode3D);
    view->setPadding(5.0, 6.0, 7.0, 8.0);

    const QString query = w.stateToUrlQuery();
    QVERIFY(!query.isEmpty());
    QVERIFY(query.contains(QStringLiteral("lon=")));
    QVERIFY(query.contains(QStringLiteral("proj=EPSG%3A3857"))
            || query.contains(QStringLiteral("proj=EPSG:3857")));

    MapWidget w2;
    QString error;
    QVERIFY2(w2.restoreFromUrlQuery(query, &error), qPrintable(error));
    const View* v2 = w2.map()->view();
    QCOMPARE(w2.viewMode(), ViewMode::Mode3D);
    QVERIFY(std::abs(v2->zoom() - 12.25) < 1e-4);
    QVERIFY(std::abs(v2->rotation() - 0.4) < 1e-3);
    QVERIFY(std::abs(v2->pitch() - 25.0) < 1e-3);
    QCOMPARE(v2->paddingLeft(), 8.0);
    const Coordinate ll = proj::toLonLat(v2->center());
    QVERIFY(std::abs(ll.x - 121.4737) < 1e-4);
    QVERIFY(std::abs(ll.y - 31.2304) < 1e-4);

    // Leading '?' accepted.
    QVERIFY(w2.restoreFromUrlQuery(QStringLiteral("?") + query, &error));

    // Invalid inputs rejected and leave state unchanged.
    const double z = v2->zoom();
    QVERIFY(!w2.restoreFromUrlQuery(QStringLiteral("lon=abc&lat=0&zoom=5"), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!w2.restoreFromUrlQuery(QStringLiteral("lon=0&lat=95&zoom=5"), &error));
    QVERIFY(!w2.restoreFromUrlQuery(QStringLiteral("lon=0&lat=0&zoom=99"), &error));
    QVERIFY(!w2.restoreFromUrlQuery(QStringLiteral("lon=0&lat=0&zoom=5&pad=1,2,3"), &error));
    QVERIFY(!w2.restoreFromUrlQuery(QString(5000, QLatin1Char('a')), &error));
    QCOMPARE(v2->zoom(), z);

    const QString query4326 = QStringLiteral("lon=116.4&lat=39.9&zoom=8&proj=EPSG:4326&mode=2D");
    QVERIFY2(w2.restoreFromUrlQuery(query4326, &error), qPrintable(error));
    QCOMPARE(v2->projectionCode(), QStringLiteral("EPSG:4326"));
    QVERIFY(std::abs(v2->center().x - 116.4) < 1e-4);
    QVERIFY(std::abs(v2->center().y - 39.9) < 1e-4);
}

void TestOlExportAndState::bookmarksPersistence()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    MapWidget w;
    View* view = w.map()->view();
    view->setCenter(proj::fromLonLat(10.0, 20.0));
    view->setZoom(6.0);
    QVERIFY(w.addBookmark(QStringLiteral("home")));
    QVERIFY(!w.addBookmark(QStringLiteral("  ")));
    view->setCenter(proj::fromLonLat(30.0, 40.0));
    view->setZoom(9.0);
    QVERIFY(w.addBookmark(QStringLiteral("office")));
    QCOMPARE(w.bookmarks(), QStringList({QStringLiteral("home"), QStringLiteral("office")}));

    view->setCenter(Coordinate(0.0, 0.0));
    view->setZoom(2.0);
    QVERIFY(w.gotoBookmark(QStringLiteral("office")));
    QVERIFY(std::abs(view->zoom() - 9.0) < 1e-9);
    QVERIFY(std::abs(proj::toLonLat(view->center()).x - 30.0) < 1e-4);
    QVERIFY(!w.gotoBookmark(QStringLiteral("missing")));

    const QString path = dir.path() + QStringLiteral("/bookmarks.json");
    QVERIFY(w.saveBookmarks(path));
    QFile file(path);
    QVERIFY(file.exists() && file.size() > 0);

    MapWidget w2;
    QString error;
    QVERIFY2(w2.loadBookmarks(path, &error), qPrintable(error));
    QCOMPARE(w2.bookmarks(), w.bookmarks());
    QVERIFY(w2.gotoBookmark(QStringLiteral("home")));
    QVERIFY(std::abs(w2.map()->view()->zoom() - 6.0) < 1e-9);

    const QString badPath = dir.path() + QStringLiteral("/bad.json");
    QFile bad(badPath);
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("{not json");
    bad.close();
    QVERIFY(!w2.loadBookmarks(badPath, &error));
    QVERIFY(!error.isEmpty());

    QVERIFY(w.removeBookmark(QStringLiteral("home")));
    QVERIFY(!w.removeBookmark(QStringLiteral("home")));
    QCOMPARE(w.bookmarks(), QStringList({QStringLiteral("office")}));
}

QTEST_MAIN(TestOlExportAndState)
#include "test_ol_export_and_state.moc"
