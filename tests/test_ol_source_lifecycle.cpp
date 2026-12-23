#include "maplite/source/TileSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QImage>
#include <QtTest>
#include <functional>

using namespace maplite;
using namespace maplite::source;

namespace {

QByteArray makePng(QColor fill = Qt::red)
{
    QImage img(8, 8, QImage::Format_RGBA8888);
    img.fill(fill);
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return bytes;
}

struct LoadRecorder {
    int loadStarted = 0;
    int loadEnded = 0;
    int tileLoadStarted = 0;
    int tileLoadEnded = 0;
    int tileReady = 0;
    int tileFailed = 0;
    int retryRequested = 0;
    QVector<QPair<int, int>> progress;
    QStringList readyCoords;

    void attach(TileSource& src)
    {
        QObject::connect(&src, &TileSource::loadStarted, [this]() { ++loadStarted; });
        QObject::connect(&src, &TileSource::loadEnded, [this]() { ++loadEnded; });
        QObject::connect(&src, &TileSource::tileLoadStarted,
                         [this](TileCoord) { ++tileLoadStarted; });
        QObject::connect(&src, &TileSource::tileLoadEnded,
                         [this](TileCoord) { ++tileLoadEnded; });
        QObject::connect(&src, &TileSource::tileReady,
                         [this](TileCoord c, QImage) {
                             ++tileReady;
                             readyCoords.append(QStringLiteral("%1/%2/%3").arg(c.z).arg(c.x).arg(c.y));
                         });
        QObject::connect(&src, &TileSource::tileFailed,
                         [this](TileCoord, QString) { ++tileFailed; });
        QObject::connect(&src, &TileSource::tileRetryRequested,
                         [this]() { ++retryRequested; });
        QObject::connect(&src, &TileSource::loadProgress,
                         [this](int loaded, int total) { progress.append({loaded, total}); });
    }
};

} // namespace

class TestOlSourceLifecycle : public QObject {
    Q_OBJECT
private slots:
    void customLoaderEventsAndProgress();
    void customLoaderFailureAndRetryCooldown();
    void cancelPendingLoadsDropsResults();
    void preloadExtentRequestsAllTiles();
    void requestHeadersAndTimeoutConfig();
};

void TestOlSourceLifecycle::customLoaderEventsAndProgress()
{
    XYZTileSource src;
    src.setDiskCacheEnabled(false);
    src.setMemoryCacheCapacity(16);
    src.setUrlTemplate(QStringLiteral("mock://tiles/{z}/{x}/{y}.png"));

    QVector<std::function<void(const QByteArray&, const QString&)>> pending;
    QStringList urls;
    src.setTileLoadFunction([&](const TileCoord&, const QString& url, TileLoadCallback cb) {
        urls.append(url);
        pending.append(cb);
    });

    LoadRecorder rec;
    rec.attach(src);

    src.requestTile(TileCoord{2, 1, 1});
    src.requestTile(TileCoord{2, 1, 2});

    QCOMPARE(urls.size(), 2);
    QCOMPARE(urls.at(0), QStringLiteral("mock://tiles/2/1/1.png"));
    QVERIFY(src.isLoading());
    QCOMPARE(src.activeTileCount(), 2);
    QCOMPARE(src.totalTileCount(), 2);
    QCOMPARE(src.loadedTileCount(), 0);
    QCOMPARE(rec.loadStarted, 1);
    QCOMPARE(rec.tileLoadStarted, 2);
    QCOMPARE(rec.loadEnded, 0);

    const QByteArray png = makePng(Qt::red);
    pending.at(0)(png, QString());
    QTRY_COMPARE(rec.tileReady, 1);
    QCOMPARE(rec.tileLoadEnded, 1);
    QCOMPARE(rec.loadEnded, 0);
    QCOMPARE(src.loadedTileCount(), 1);

    pending.at(1)(png, QString());
    QTRY_COMPARE(rec.tileReady, 2);
    QTRY_COMPARE(rec.loadEnded, 1);
    QCOMPARE(rec.tileLoadEnded, 2);
    QCOMPARE(src.isLoading(), false);
    QCOMPARE(src.lastLoadedTileCount(), 2);
    QCOMPARE(src.lastTotalTileCount(), 2);
    QVERIFY(rec.progress.last() == qMakePair(2, 2));
    // 进度单调且不超出 total。
    int prev = 0;
    for (const auto& p : rec.progress) {
        QVERIFY(p.first >= prev);
        QVERIFY(p.first <= p.second);
        prev = p.first;
    }
    QVERIFY(!src.getMemoryCachedTile(TileCoord{2, 1, 1}).isNull());
    QVERIFY(rec.readyCoords.contains(QStringLiteral("2/1/1")));

    // 已缓存瓦片不重复请求；重新请求不产生新事件。
    const int callsBefore = urls.size();
    src.requestTile(TileCoord{2, 1, 1});
    QCoreApplication::processEvents();
    QCOMPARE(urls.size(), callsBefore);
    QCOMPARE(rec.loadStarted, 1);
}

void TestOlSourceLifecycle::customLoaderFailureAndRetryCooldown()
{
    XYZTileSource src;
    src.setDiskCacheEnabled(false);
    src.setMemoryCacheCapacity(8);
    src.setUrlTemplate(QStringLiteral("mock://fail/{z}/{x}/{y}.png"));
    src.setRetryBackoff(30, 60);

    int calls = 0;
    QVector<TileLoadCallback> callbacks;
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        ++calls;
        callbacks.append(cb);
    });

    LoadRecorder rec;
    rec.attach(src);

    src.requestTile(TileCoord{3, 2, 1});
    QCOMPARE(calls, 1);
    callbacks.takeFirst()(QByteArray(), QStringLiteral("simulated failure"));
    QTRY_COMPARE(rec.tileFailed, 1);
    QTRY_COMPARE(rec.loadEnded, 1);
    QCOMPARE(rec.tileReady, 0);
    QCOMPARE(rec.tileLoadEnded, 1);
    QVERIFY(rec.progress.last() == qMakePair(1, 1));

    // 退避冷却期内再次请求应被拦截。
    src.requestTile(TileCoord{3, 2, 1});
    QCOMPARE(calls, 1);

    QTest::qWait(40);
    src.requestTile(TileCoord{3, 2, 1});
    QCoreApplication::processEvents();
    QCOMPARE(calls, 2);
    callbacks.takeFirst()(makePng(Qt::green), QString());
    QTRY_COMPARE(rec.tileReady, 1);
    QTRY_COMPARE(rec.loadEnded, 2);
    QVERIFY(!src.getMemoryCachedTile(TileCoord{3, 2, 1}).isNull());
}

void TestOlSourceLifecycle::cancelPendingLoadsDropsResults()
{
    XYZTileSource src;
    src.setDiskCacheEnabled(false);
    src.setUrlTemplate(QStringLiteral("mock://cancel/{z}/{x}/{y}.png"));
    QVector<TileLoadCallback> callbacks;
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        callbacks.append(cb);
    });

    LoadRecorder rec;
    rec.attach(src);

    src.requestTile(TileCoord{1, 0, 0});
    src.requestTile(TileCoord{1, 1, 1});
    QCOMPARE(callbacks.size(), 2);
    QVERIFY(src.isLoading());

    src.cancelPendingLoads();
    QCOMPARE(src.isLoading(), false);
    QCOMPARE(rec.loadEnded, 1);

    // 取消后到达的回调不得再发出 tileReady/loadEnded。
    for (auto& cb : callbacks) {
        cb(makePng(), QString());
    }
    QCoreApplication::processEvents();
    QTest::qWait(10);
    QCOMPARE(rec.tileReady, 0);
    QCOMPARE(rec.tileLoadEnded, 0);
    QCOMPARE(rec.loadEnded, 1);
    QVERIFY(src.getMemoryCachedTile(TileCoord{1, 0, 0}).isNull());
}

void TestOlSourceLifecycle::preloadExtentRequestsAllTiles()
{
    XYZTileSource src;
    src.setDiskCacheEnabled(false);
    src.setMemoryCacheCapacity(64);
    src.setUrlTemplate(QStringLiteral("mock://preload/{z}/{x}/{y}.png"));
    int calls = 0;
    const QByteArray png = makePng(Qt::blue);
    src.setTileLoadFunction([&](const TileCoord&, const QString&, TileLoadCallback cb) {
        ++calls;
        cb(png, QString());
    });

    LoadRecorder rec;
    rec.attach(src);

    // zoom 0 => 1 tile, zoom 1 => 4 tiles, total 5.
    src.preloadExtent(Extent::world3857(), 0, 1);
    QTRY_COMPARE_WITH_TIMEOUT(rec.tileReady, 5, 2000);
    QTRY_COMPARE(rec.loadEnded, 1);
    QCOMPARE(calls, 5);
    QCOMPARE(rec.loadStarted, 1);
    QCOMPARE(rec.tileLoadStarted, 5);
    QCOMPARE(rec.tileLoadEnded, 5);
    QVERIFY(!src.getMemoryCachedTile(TileCoord{0, 0, 0}).isNull());
    QVERIFY(!src.getMemoryCachedTile(TileCoord{1, 0, 0}).isNull());
    QVERIFY(!src.getMemoryCachedTile(TileCoord{1, 1, 1}).isNull());
}

void TestOlSourceLifecycle::requestHeadersAndTimeoutConfig()
{
    XYZTileSource src;
    src.setRequestHeaders({{QByteArray("X-Test"), QByteArray("1")}});
    QCOMPARE(src.requestHeaders().size(), 1);
    QCOMPARE(src.requestHeaders().first().first, QByteArray("X-Test"));
    src.setRequestTimeoutMs(1234);
    QCOMPARE(src.requestTimeoutMs(), 1234);
    src.setRequestTimeoutMs(-5); // clamped to >= 1
    QVERIFY(src.requestTimeoutMs() >= 1);
    // Base pointer access works (polymorphic TileSource API).
    TileSource* base = &src;
    QCOMPARE(base->projectionCode(), QStringLiteral("EPSG:3857"));
    QVERIFY(base->hasCustomTileLoadFunction() == false);
}

QTEST_MAIN(TestOlSourceLifecycle)
#include "test_ol_source_lifecycle.moc"
