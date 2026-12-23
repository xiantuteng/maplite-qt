#include "maplite/interaction/FeatureAnimation.h"

#include "maplite/geom/Geometry.h"
#include "maplite/source/VectorSource.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace maplite {

FeatureAnimator::FeatureAnimator(source::VectorSource* source, const QString& featureId,
                                 QObject* parent)
    : QObject(parent)
    , source_(source)
    , featureId_(featureId)
{
    timer_.setInterval(16);
    connect(&timer_, &QTimer::timeout, this, [this]() {
        if (running_ && !paused_) {
            stepAnimation(clock_.elapsed());
        }
    });
}

void FeatureAnimator::setSource(source::VectorSource* source)
{
    source_ = source;
}

void FeatureAnimator::setFeatureId(const QString& id)
{
    featureId_ = id;
}

void FeatureAnimator::setPath(const QVector<Coordinate>& path)
{
    path_ = path;
}

void FeatureAnimator::setDurationMs(int durationMs)
{
    durationMs_ = std::max(1, durationMs);
}

int FeatureAnimator::currentFrame() const
{
    if (frameCount_ <= 1) {
        return 0;
    }
    const int f = static_cast<int>(std::floor(progress_ * frameCount_));
    return std::clamp(f, 0, frameCount_ - 1);
}

void FeatureAnimator::start()
{
    if (!source_ || featureId_.isEmpty()) {
        return;
    }
    running_ = true;
    paused_ = false;
    progress_ = 0.0;
    restartClock();
    if (!timer_.isActive()) {
        timer_.start();
    }
    applyProgress(0.0);
    emit started();
    emit stateChanged();
}

void FeatureAnimator::pause()
{
    if (!running_ || paused_) {
        return;
    }
    paused_ = true;
    pausedElapsed_ = clock_.elapsed();
    timer_.stop();
    emit stateChanged();
}

void FeatureAnimator::resume()
{
    if (!running_ || !paused_) {
        return;
    }
    paused_ = false;
    // Restart clock shifted by elapsed progress: simplest restart with remaining time by
    // treating progress as elapsed fraction.
    clock_.restart();
    pausedElapsed_ = static_cast<qint64>(progress_ * durationMs_);
    timer_.start();
    emit stateChanged();
}

void FeatureAnimator::stop()
{
    if (!running_) {
        return;
    }
    running_ = false;
    paused_ = false;
    timer_.stop();
    emit stateChanged();
}

void FeatureAnimator::reset()
{
    timer_.stop();
    running_ = false;
    paused_ = false;
    progress_ = 0.0;
    pausedElapsed_ = 0;
    emit stateChanged();
}

void FeatureAnimator::restartClock()
{
    pausedElapsed_ = 0;
    clock_.restart();
}

void FeatureAnimator::stepAnimation(qint64 elapsedMs)
{
    if (!running_ || paused_) {
        return;
    }
    const qint64 totalElapsed = pausedElapsed_ + std::max<qint64>(0, elapsedMs);
    double linear = static_cast<double>(totalElapsed) / static_cast<double>(durationMs_);
    if (linear >= 1.0) {
        if (loop_) {
            linear = std::fmod(linear, 1.0);
            pausedElapsed_ = 0;
            clock_.restart();
            applyProgress(linear);
            return;
        }
        linear = 1.0;
    }
    applyProgress(linear);
    if (linear >= 1.0 && !loop_) {
        running_ = false;
        paused_ = false;
        timer_.stop();
        emit stateChanged();
        emit finished();
    }
}

void FeatureAnimator::applyProgress(double linearProgress)
{
    progress_ = std::clamp(linearProgress, 0.0, 1.0);
    if (!source_) {
        return;
    }
    auto feature = source_->featureById(featureId_);
    if (!feature) {
        return;
    }
    const double eased = easing_ ? easing_(progress_) : progress_;
    if (!path_.isEmpty() && feature->geometry()) {
        Coordinate target;
        if (path_.size() == 1) {
            target = path_.first();
        } else {
            const double scaled = std::clamp(eased, 0.0, 1.0) * (path_.size() - 1);
            const int i = std::min(static_cast<int>(std::floor(scaled)), static_cast<int>(path_.size()) - 2);
            const double t = scaled - i;
            const Coordinate& a = path_.at(i);
            const Coordinate& b = path_.at(i + 1);
            target = Coordinate(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                                a.z + (b.z - a.z) * t);
            target.hasZ = a.hasZ || b.hasZ;
        }
        if (feature->geometry()->type() == GeometryType::Point) {
            auto* p = static_cast<geom::Point*>(feature->geometry().get());
            if (!p->isEmpty()) {
                p->setCoordinate(target);
            }
        } else {
            // Translate whole geometry relative to its original anchor along path[0] -> target.
            const Coordinate delta(target.x - path_.first().x, target.y - path_.first().y);
            // Only apply incremental delta each step based on stored property to avoid drift.
            const double prev = feature->property(QStringLiteral("__animPrevX"), path_.first().x).toDouble();
            const double prevY = feature->property(QStringLiteral("__animPrevY"), path_.first().y).toDouble();
            const double dx = target.x - prev;
            const double dy = target.y - prevY;
            Q_UNUSED(delta);
            if (std::abs(dx) > 1e-12 || std::abs(dy) > 1e-12) {
                std::function<void(geom::Geometry&)> move = [&](geom::Geometry& g) {
                    switch (g.type()) {
                    case GeometryType::Point: {
                        auto& p = static_cast<geom::Point&>(g);
                        Coordinate c = p.coordinate();
                        c.x += dx; c.y += dy;
                        p.setCoordinate(c);
                        break;
                    }
                    case GeometryType::LineString: {
                        auto& l = static_cast<geom::LineString&>(g);
                        auto cs = l.coordinates();
                        for (auto& c : cs) { c.x += dx; c.y += dy; }
                        l.setCoordinates(cs);
                        break;
                    }
                    case GeometryType::Polygon: {
                        auto& p = static_cast<geom::Polygon&>(g);
                        auto rings = p.rings();
                        for (auto& ring : rings) for (auto& c : ring) { c.x += dx; c.y += dy; }
                        p.setRings(rings);
                        break;
                    }
                    default: break;
                    }
                };
                move(*feature->geometry());
            }
            feature->properties().insert(QStringLiteral("__animPrevX"), target.x);
            feature->properties().insert(QStringLiteral("__animPrevY"), target.y);
        }
    }
    if (!frameProperty_.isEmpty() && frameCount_ > 1) {
        feature->properties().insert(frameProperty_, currentFrame());
    }
    if (updateCallback_) {
        updateCallback_(*feature, eased, currentFrame());
    }
    source_->notifyFeatureChanged(featureId_);
    emit updated(progress_);
}

} // namespace maplite
