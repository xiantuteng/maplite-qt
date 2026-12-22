#include "maplite/qt/FrameRateMonitor.h"

#include <QtTest>
#include <cmath>
#include <limits>

using namespace maplite::qt;

class TestFrameRateMonitor : public QObject {
    Q_OBJECT
private slots:
    void startsEmpty();
    void steadySixtyFps();
    void smoothingReactsToDrops();
    void historyIsBounded();
    void idleGapIsIgnored();
    void invalidTimestampsIgnored();
    void resetClearsEverything();
    void frameTimeMatchesFps();
};

void TestFrameRateMonitor::startsEmpty()
{
    FrameRateMonitor monitor;
    QVERIFY(!monitor.hasSample());
    QCOMPARE(monitor.currentFps(), 0.0);
    QCOMPARE(monitor.frameTimeMs(), 0.0);
    QVERIFY(monitor.history().isEmpty());
    QVERIFY(!monitor.recordFrame(0.0));
    QVERIFY(!monitor.hasSample());
}

void TestFrameRateMonitor::steadySixtyFps()
{
    FrameRateMonitor monitor;
    double t = 10.0;
    monitor.recordFrame(t); // 基准帧
    for (int i = 0; i < 60; ++i) {
        t += 1.0 / 60.0;
        QVERIFY(monitor.recordFrame(t));
    }
    QVERIFY(monitor.hasSample());
    QVERIFY(std::abs(monitor.currentFps() - 60.0) < 0.05);
    QVERIFY(std::abs(monitor.frameTimeMs() - 1000.0 / 60.0) < 0.05);
    QCOMPARE(monitor.history().size(), 60);
}

void TestFrameRateMonitor::smoothingReactsToDrops()
{
    FrameRateMonitor monitor;
    double t = 0.0;
    monitor.recordFrame(t);
    for (int i = 0; i < 30; ++i) {
        t += 1.0 / 60.0;
        monitor.recordFrame(t);
    }
    QVERIFY(std::abs(monitor.currentFps() - 60.0) < 0.1);
    // 降到 20 FPS（每帧 50ms），平滑值应逐步下降并最终收敛到 20。
    for (int i = 0; i < 120; ++i) {
        t += 0.05;
        QVERIFY(monitor.recordFrame(t));
    }
    QVERIFY(monitor.currentFps() < 22.0);
    QVERIFY(monitor.currentFps() > 19.5);
    QVERIFY(static_cast<double>(monitor.history().last()) < 22.0);
}

void TestFrameRateMonitor::historyIsBounded()
{
    FrameRateMonitor monitor(10);
    double t = 0.0;
    monitor.recordFrame(t);
    for (int i = 0; i < 25; ++i) {
        t += 1.0 / 30.0;
        monitor.recordFrame(t);
    }
    QCOMPARE(monitor.history().size(), 10);
    QCOMPARE(monitor.historyCapacity(), 10);
}

void TestFrameRateMonitor::idleGapIsIgnored()
{
    FrameRateMonitor monitor;
    double t = 0.0;
    monitor.recordFrame(t);
    for (int i = 0; i < 10; ++i) {
        t += 1.0 / 60.0;
        monitor.recordFrame(t);
    }
    const int beforeGap = monitor.history().size();
    const double fpsBeforeGap = monitor.currentFps();
    // 空闲 2 秒后恢复：该长间隔不计入，不产生历史样本。
    t += 2.0;
    QVERIFY(!monitor.recordFrame(t));
    QCOMPARE(monitor.history().size(), beforeGap);
    QCOMPARE(monitor.currentFps(), 0.0);
    QVERIFY(!monitor.hasSample());
    // 恢复后的下一帧按新周期采样。
    t += 1.0 / 30.0;
    QVERIFY(monitor.recordFrame(t));
    QCOMPARE(monitor.history().size(), beforeGap + 1);
    QVERIFY(std::abs(monitor.currentFps() - 30.0) < 0.05);
    QVERIFY(fpsBeforeGap > 59.0);
}

void TestFrameRateMonitor::invalidTimestampsIgnored()
{
    FrameRateMonitor monitor;
    QVERIFY(!monitor.recordFrame(-1.0));
    QVERIFY(!monitor.recordFrame(std::numeric_limits<double>::quiet_NaN()));
    QVERIFY(!monitor.recordFrame(std::numeric_limits<double>::infinity()));
    QVERIFY(!monitor.recordFrame(1.0));
    // 非递增时间戳不产生采样，也不破坏基准。
    QVERIFY(!monitor.recordFrame(1.0));
    QVERIFY(!monitor.recordFrame(0.5));
    QVERIFY(!monitor.hasSample());
    QVERIFY(monitor.recordFrame(1.0 + 1.0 / 50.0));
    QVERIFY(std::abs(monitor.currentFps() - 50.0) < 0.05);
}

void TestFrameRateMonitor::resetClearsEverything()
{
    FrameRateMonitor monitor;
    monitor.recordFrame(0.0);
    monitor.recordFrame(0.02);
    QVERIFY(monitor.hasSample());
    QVERIFY(!monitor.history().isEmpty());
    monitor.reset();
    QVERIFY(!monitor.hasSample());
    QCOMPARE(monitor.currentFps(), 0.0);
    QVERIFY(monitor.history().isEmpty());
    // reset 后第一帧重新作为基准。
    QVERIFY(!monitor.recordFrame(5.0));
    QVERIFY(monitor.recordFrame(5.02));
    QVERIFY(std::abs(monitor.currentFps() - 50.0) < 0.05);
}

void TestFrameRateMonitor::frameTimeMatchesFps()
{
    FrameRateMonitor monitor;
    monitor.setSmoothingTimeConstant(0.0); // 关闭平滑，直接取瞬时值
    monitor.recordFrame(0.0);
    monitor.recordFrame(0.04);
    QVERIFY(std::abs(monitor.currentFps() - 25.0) < 0.01);
    QVERIFY(std::abs(monitor.frameTimeMs() - 40.0) < 0.05);
}

QTEST_MAIN(TestFrameRateMonitor)
#include "test_frame_rate_monitor.moc"
