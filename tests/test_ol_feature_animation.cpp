#include "maplite/core/Coordinate.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/FeatureAnimation.h"
#include "maplite/source/VectorSource.h"

#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace maplite;

class TestOlFeatureAnimation : public QObject {
    Q_OBJECT
private slots:
    void movesPointAlongPathWithFrames();
    void loopsPausesAndFinishes();
    void customUpdateCallbackPulse();
};

void TestOlFeatureAnimation::movesPointAlongPathWithFrames()
{
    source::VectorSource src;
    auto feat = std::make_shared<Feature>(
        QStringLiteral("mover"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    src.addFeature(feat);
    FeatureAnimator anim(&src, QStringLiteral("mover"));
    anim.setPath({Coordinate(0.0, 0.0), Coordinate(100.0, 0.0), Coordinate(100.0, 100.0)});
    anim.setDurationMs(1000);
    anim.setFrameCount(4);
    anim.setFrameProperty(QStringLiteral("frame"));
    QSignalSpy started(&anim, &FeatureAnimator::started);
    QSignalSpy updated(&anim, &FeatureAnimator::updated);
    QSignalSpy finished(&anim, &FeatureAnimator::finished);
    anim.start();
    QVERIFY(anim.isRunning());
    QCOMPARE(started.count(), 1);
    // Linear interpolation along length parameter: 0.25 => midpoint of first segment (50,0).
    anim.stepAnimation(250);
    QVERIFY(std::abs(anim.progress() - 0.25) < 1e-9);
    const auto p1 = static_cast<const geom::Point*>(src.featureById(QStringLiteral("mover"))->geometry().get());
    QVERIFY(p1 && std::abs(p1->coordinate().x - 50.0) < 1e-6);
    QCOMPARE(src.featureById(QStringLiteral("mover"))->property(QStringLiteral("frame")).toInt(), 1);
    // 0.5 => vertex (100,0) exactly.
    anim.stepAnimation(500);
    const auto p2 = static_cast<const geom::Point*>(src.featureById(QStringLiteral("mover"))->geometry().get());
    QVERIFY(std::abs(p2->coordinate().x - 100.0) < 1e-6);
    QVERIFY(std::abs(p2->coordinate().y) < 1e-6);
    // Finish at 1.0 => (100,100).
    anim.stepAnimation(1000);
    QVERIFY(!anim.isRunning());
    QCOMPARE(finished.count(), 1);
    const auto p3 = static_cast<const geom::Point*>(src.featureById(QStringLiteral("mover"))->geometry().get());
    QVERIFY(std::abs(p3->coordinate().y - 100.0) < 1e-6);
    QVERIFY(updated.count() >= 3);
}

void TestOlFeatureAnimation::loopsPausesAndFinishes()
{
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("f"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    FeatureAnimator anim(&src, QStringLiteral("f"));
    anim.setPath({Coordinate(0.0, 0.0), Coordinate(10.0, 0.0)});
    anim.setDurationMs(100);
    anim.setLoop(true);
    anim.start();
    anim.stepAnimation(150); // wraps to 0.5
    QVERIFY(anim.isRunning());
    QVERIFY(std::abs(anim.progress() - 0.5) < 1e-9);
    const auto p = static_cast<const geom::Point*>(src.featureById(QStringLiteral("f"))->geometry().get());
    QVERIFY(std::abs(p->coordinate().x - 5.0) < 1e-6);

    anim.pause();
    QVERIFY(anim.isPaused());
    anim.stepAnimation(100); // ignored while paused
    QVERIFY(std::abs(anim.progress() - 0.5) < 1e-9);
    anim.resume();
    anim.stepAnimation(25);
    QVERIFY(std::abs(anim.progress() - 0.75) < 1e-9);
    anim.stop();
    QVERIFY(!anim.isRunning());
    anim.reset();
    QCOMPARE(anim.progress(), 0.0);

    // Non-loop finishes and stops.
    anim.setLoop(false);
    anim.start();
    anim.stepAnimation(200);
    QVERIFY(!anim.isRunning());
    QVERIFY(std::abs(anim.progress() - 1.0) < 1e-9);
}

void TestOlFeatureAnimation::customUpdateCallbackPulse()
{
    source::VectorSource src;
    src.addFeature(std::make_shared<Feature>(
        QStringLiteral("p"), std::make_shared<geom::Point>(Coordinate(0.0, 0.0))));
    FeatureAnimator anim(&src, QStringLiteral("p"));
    anim.setDurationMs(200);
    anim.setEasing([](double t) { return t * t; });
    anim.setUpdateCallback([](Feature& f, double progress, int) {
        f.properties().insert(QStringLiteral("pulse"), 0.5 - 0.5 * std::cos(progress * 2.0 * 3.14159265358979323846));
    });
    anim.start();
    anim.stepAnimation(100);
    QVERIFY(std::abs(anim.progress() - 0.5) < 1e-9);
    const double pulse = src.featureById(QStringLiteral("p"))->property(QStringLiteral("pulse")).toDouble();
    QVERIFY(std::abs(pulse - 0.5) < 1e-6);
    anim.stop();
}

QTEST_MAIN(TestOlFeatureAnimation)
#include "test_ol_feature_animation.moc"
