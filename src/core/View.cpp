#include "maplite/core/View.h"

#include <QtMath>
#include <algorithm>
#include <cmath>

namespace maplite {

View::View(QObject* parent)
    : QObject(parent)
{
    proj::ProjectionRegistry::instance().ensureBuiltIns();
    center_ = proj::fromLonLat(0.0, 0.0);

    animationTimer_.setInterval(16);
    connect(&animationTimer_, &QTimer::timeout, this, [this]() {
        if (animationActive_) {
            stepAnimation(animationClock_.elapsed());
        }
    });
    moveEndTimer_.setSingleShot(true);
    moveEndTimer_.setInterval(50);
    connect(&moveEndTimer_, &QTimer::timeout, this, &View::emitMoveEndedNow);
}

void View::notifyMoving()
{
    if (!moving_) {
        moving_ = true;
        emit moveStarted();
    }
    moveEndTimer_.start();
}

void View::emitMoveEndedNow()
{
    if (!moving_) {
        return;
    }
    moveEndTimer_.stop();
    moving_ = false;
    emit moveEnded();
}

void View::stopAnimationTimer()
{
    animationTimer_.stop();
}

void View::emitViewChanged()
{
    emit viewChanged();
}

double View::clampZoom(double z) const
{
    const double lo = std::min(minZoom_, maxZoom_);
    const double hi = std::max(minZoom_, maxZoom_);
    return std::clamp(z, lo, hi);
}

double View::applyResolutionConstraint(double zoom) const
{
    if (!constrainResolution_) {
        return zoom;
    }
    return std::round(zoom);
}

Coordinate View::applyCenterConstraints(const Coordinate& center) const
{
    if (!constrainExtent_.isValid()) {
        return center;
    }
    Coordinate c = center;
    c.x = std::clamp(c.x, constrainExtent_.minX, constrainExtent_.maxX);
    c.y = std::clamp(c.y, constrainExtent_.minY, constrainExtent_.maxY);
    return c;
}

double View::clampPitch(double p) const
{
    return std::clamp(p, 0.0, kMaxPitch3D);
}

void View::setCenter(const Coordinate& center)
{
    if (animationActive_ && !applyingAnimation_) {
        cancelAnimation();
    }
    const Coordinate constrained = applyCenterConstraints(center);
    if (center_.approximatelyEqual(constrained, 1e-9)) {
        return;
    }
    notifyMoving();
    center_ = constrained;
    emit centerChanged();
    emitViewChanged();
}

void View::setZoom(double zoom)
{
    if (animationActive_ && !applyingAnimation_) {
        cancelAnimation();
    }
    const double z = clampZoom(applyResolutionConstraint(zoom));
    if (std::abs(z - zoom_) < 1e-12) {
        return;
    }
    notifyMoving();
    zoom_ = z;
    emit zoomChanged(zoom_);
    emitViewChanged();
}

double View::resolution() const
{
    const proj::Projection proj = proj::ProjectionRegistry::instance().get(projectionCode_);
    double initial = proj::kInitialResolution3857;
    if (proj.isValid() && !proj.tileGrid().resolutions().isEmpty()) {
        initial = proj.tileGrid().resolution(0);
    } else if (projectionCode_.compare(QStringLiteral("EPSG:4326"), Qt::CaseInsensitive) == 0) {
        initial = 180.0 / 256.0;
    }
    return initial / std::pow(2.0, zoom_);
}

void View::setResolution(double resolution)
{
    if (!(resolution > 0.0)) {
        return;
    }
    const proj::Projection proj = proj::ProjectionRegistry::instance().get(projectionCode_);
    double initial = proj::kInitialResolution3857;
    if (proj.isValid() && !proj.tileGrid().resolutions().isEmpty()) {
        initial = proj.tileGrid().resolution(0);
    } else if (projectionCode_.compare(QStringLiteral("EPSG:4326"), Qt::CaseInsensitive) == 0) {
        initial = 180.0 / 256.0;
    }
    setZoom(std::log2(initial / resolution));
}

void View::setRotation(double rotationRad)
{
    if (animationActive_ && !applyingAnimation_) {
        cancelAnimation();
    }
    // Normalize to [-pi, pi]
    double r = std::fmod(rotationRad, 2.0 * proj::kPi);
    if (r > proj::kPi) {
        r -= 2.0 * proj::kPi;
    }
    if (r < -proj::kPi) {
        r += 2.0 * proj::kPi;
    }
    if (std::abs(r - rotation_) < 1e-12) {
        return;
    }
    notifyMoving();
    rotation_ = r;
    emit rotationChanged(rotation_);
    emitViewChanged();
}

void View::setPitch(double pitchDeg)
{
    if (animationActive_ && !applyingAnimation_) {
        cancelAnimation();
    }
    const double p = clampPitch(pitchDeg);
    if (std::abs(p - pitch_) < 1e-12) {
        return;
    }
    notifyMoving();
    pitch_ = p;
    emit pitchChanged(pitch_);
    emitViewChanged();
}

void View::setMode(ViewMode mode)
{
    if (mode_ == mode) {
        return;
    }
    mode_ = mode;
    if (mode_ == ViewMode::Mode3D && pitch_ < 1e-6) {
        pitch_ = 45.0;
        emit pitchChanged(pitch_);
    }
    emit modeChanged(mode_);
    emitViewChanged();
}

void View::setProjection(const QString& code)
{
    const QString normalized = code.trimmed().toUpper();
    if (normalized == projectionCode_) {
        return;
    }
    if (!proj::ProjectionRegistry::instance().has(normalized)) {
        return;
    }

    const Coordinate oldCenter = center_;
    const QString oldCode = projectionCode_;
    const double oldRes = resolution();

    const proj::Projection oldProj = proj::ProjectionRegistry::instance().get(oldCode);
    const proj::Projection newProj = proj::ProjectionRegistry::instance().get(normalized);
    const bool oldDeg = oldProj.units().compare(QStringLiteral("degrees"), Qt::CaseInsensitive) == 0;
    const bool newDeg = newProj.units().compare(QStringLiteral("degrees"), Qt::CaseInsensitive) == 0;

    // Convert resolution between degree-based and meter-based projections so the
    // visible horizontal span stays consistent when switching projections.
    constexpr double kMetersPerDegree = proj::kEarthRadius * proj::kPi / 180.0;
    double newRes = oldRes;
    if (oldDeg && !newDeg) {
        newRes = oldRes * kMetersPerDegree;
    } else if (!oldDeg && newDeg) {
        newRes = oldRes / kMetersPerDegree;
    }

    center_ = proj::transform(oldCenter, oldCode, normalized);
    projectionCode_ = normalized;

    // Preserve approximate ground resolution.
    setResolution(newRes);

    emit centerChanged();
    emit projectionChanged(projectionCode_);
    emitViewChanged();
}

void View::setPadding(double top, double right, double bottom, double left)
{
    const double t = std::max(0.0, top);
    const double r = std::max(0.0, right);
    const double b = std::max(0.0, bottom);
    const double l = std::max(0.0, left);
    if (std::abs(t - paddingTop_) < 1e-12 && std::abs(r - paddingRight_) < 1e-12
        && std::abs(b - paddingBottom_) < 1e-12 && std::abs(l - paddingLeft_) < 1e-12) {
        return;
    }
    paddingTop_ = t;
    paddingRight_ = r;
    paddingBottom_ = b;
    paddingLeft_ = l;
    emitViewChanged();
}

void View::setPadding(double all)
{
    setPadding(all, all, all, all);
}

void View::clearPadding()
{
    setPadding(0.0, 0.0, 0.0, 0.0);
}

bool View::hasPadding() const
{
    return paddingTop_ > 0.0 || paddingRight_ > 0.0 || paddingBottom_ > 0.0
        || paddingLeft_ > 0.0;
}

QPointF View::contentCenter(int widthPx, int heightPx) const
{
    const double w = static_cast<double>(std::max(1, widthPx));
    const double h = static_cast<double>(std::max(1, heightPx));
    return QPointF((w + paddingLeft_ - paddingRight_) * 0.5,
                   (h + paddingTop_ - paddingBottom_) * 0.5);
}

void View::fitExtent(const Extent& extent, int widthPx, int heightPx, double paddingPx)
{
    if (!extent.isValid() || widthPx <= 0 || heightPx <= 0) {
        return;
    }
    const double pad = std::max(0.0, paddingPx);
    const double w = std::max(
        1.0, static_cast<double>(widthPx) - paddingLeft_ - paddingRight_ - 2.0 * pad);
    const double h = std::max(
        1.0, static_cast<double>(heightPx) - paddingTop_ - paddingBottom_ - 2.0 * pad);
    const double res = std::max(extent.width() / w, extent.height() / h);
    setCenter(extent.center());
    setResolution(res);
}

Extent View::calculateExtent(int widthPx, int heightPx) const
{
    if (widthPx <= 0 || heightPx <= 0) {
        return Extent::empty();
    }
    const double res = resolution();
    const double availW = std::max(1.0, static_cast<double>(widthPx) - paddingLeft_ - paddingRight_);
    const double availH = std::max(1.0, static_cast<double>(heightPx) - paddingTop_ - paddingBottom_);
    const double halfW = 0.5 * availW * res;
    const double halfH = 0.5 * availH * res;
    if (std::abs(rotation_) < 1e-12) {
        return Extent(center_.x - halfW, center_.y - halfH, center_.x + halfW, center_.y + halfH);
    }
    const double cosR = std::cos(rotation_);
    const double sinR = std::sin(rotation_);
    const double corners[4][2] = {
        {-halfW, -halfH}, {halfW, -halfH}, {halfW, halfH}, {-halfW, halfH}
    };
    Extent e = Extent::empty();
    for (const auto& corner : corners) {
        const double x = center_.x + corner[0] * cosR - corner[1] * sinR;
        const double y = center_.y + corner[0] * sinR + corner[1] * cosR;
        e.expand(x, y);
    }
    return e;
}

void View::animateTo(const AnimationOptions& options)
{
    animateSequence(QVector<AnimationOptions>{options});
}

void View::animateSequence(const QVector<AnimationOptions>& segments)
{
    if (segments.isEmpty()) {
        return;
    }
    if (animationActive_) {
        animationActive_ = false;
        stopAnimationTimer();
        emit animationCanceled();
    }
    animationSegments_.clear();
    for (const AnimationOptions& seg : segments) {
        animationSegments_.append(seg);
    }
    animationSegmentIndex_ = 0;
    animationActive_ = true;
    animationProgress_ = 0.0;
    emit animationStarted();
    startNextAnimationSegment();
}

void View::startNextAnimationSegment()
{
    if (!animationActive_ || animationSegmentIndex_ < 0
        || animationSegmentIndex_ >= animationSegments_.size()) {
        animationActive_ = false;
        stopAnimationTimer();
        return;
    }
    const AnimationOptions& opt = animationSegments_.at(animationSegmentIndex_);
    animStartCenter_ = center_;
    animStartZoom_ = zoom_;
    animStartRotation_ = rotation_;
    animStartPitch_ = pitch_;
    animTargetCenter_ = opt.center.value_or(center_);
    animTargetZoom_ = clampZoom(applyResolutionConstraint(opt.zoom.value_or(zoom_)));
    animTargetPitch_ = clampPitch(opt.pitchDeg.value_or(pitch_));
    const double targetRot = opt.rotationRad.value_or(rotation_);
    // 取最短旋转路径。
    animTargetRotation_ = animStartRotation_
        + std::remainder(targetRot - animStartRotation_, 2.0 * proj::kPi);
    animationProgress_ = 0.0;
    animationClock_.start();
    if (!animationTimer_.isActive()) {
        animationTimer_.start();
    }
    notifyMoving();
}

void View::stepAnimation(qint64 nowMs)
{
    if (!animationActive_ || animationSegmentIndex_ < 0
        || animationSegmentIndex_ >= animationSegments_.size()) {
        return;
    }
    const AnimationOptions& opt = animationSegments_.at(animationSegmentIndex_);
    const double duration = static_cast<double>(std::max(1, opt.durationMs));
    const double t = std::clamp(static_cast<double>(nowMs) / duration, 0.0, 1.0);
    double eased = opt.easing ? opt.easing(t) : (t * t * (3.0 - 2.0 * t));
    eased = std::clamp(eased, 0.0, 1.0);
    Coordinate c(animStartCenter_.x + (animTargetCenter_.x - animStartCenter_.x) * eased,
                 animStartCenter_.y + (animTargetCenter_.y - animStartCenter_.y) * eased,
                 animStartCenter_.z + (animTargetCenter_.z - animStartCenter_.z) * eased);
    c.hasZ = animStartCenter_.hasZ || animTargetCenter_.hasZ;
    const double z = animStartZoom_ + (animTargetZoom_ - animStartZoom_) * eased;
    const double rot = animStartRotation_ + (animTargetRotation_ - animStartRotation_) * eased;
    const double pitch = animStartPitch_ + (animTargetPitch_ - animStartPitch_) * eased;

    applyingAnimation_ = true;
    setCenter(c);
    setZoom(z);
    setRotation(rot);
    setPitch(pitch);
    applyingAnimation_ = false;

    animationProgress_ = eased;
    emit animationStep(eased);

    if (t >= 1.0) {
        // 精确落到目标值（避免浮点误差），并进入下一段或结束。
        applyingAnimation_ = true;
        setCenter(animTargetCenter_);
        setZoom(animTargetZoom_);
        setRotation(animTargetRotation_);
        setPitch(animTargetPitch_);
        applyingAnimation_ = false;
        ++animationSegmentIndex_;
        if (animationSegmentIndex_ < animationSegments_.size()) {
            startNextAnimationSegment();
        } else {
            animationActive_ = false;
            animationSegmentIndex_ = 0;
            animationSegments_.clear();
            animationProgress_ = 0.0;
            stopAnimationTimer();
            emit animationFinished();
            emitMoveEndedNow();
        }
    }
}

void View::cancelAnimation()
{
    if (!animationActive_) {
        return;
    }
    animationActive_ = false;
    animationSegmentIndex_ = 0;
    animationSegments_.clear();
    animationProgress_ = 0.0;
    stopAnimationTimer();
    emit animationCanceled();
}

void View::setMinZoom(double zoom)
{
    if (!std::isfinite(zoom)) {
        return;
    }
    if (std::abs(zoom - minZoom_) < 1e-12) {
        return;
    }
    minZoom_ = zoom;
    if (maxZoom_ < minZoom_) {
        maxZoom_ = minZoom_;
    }
    setZoom(zoom_);
    emitViewChanged();
}

void View::setMaxZoom(double zoom)
{
    if (!std::isfinite(zoom)) {
        return;
    }
    if (std::abs(zoom - maxZoom_) < 1e-12) {
        return;
    }
    maxZoom_ = zoom;
    if (minZoom_ > maxZoom_) {
        minZoom_ = maxZoom_;
    }
    setZoom(zoom_);
    emitViewChanged();
}

void View::setConstrainExtent(const Extent& extent)
{
    constrainExtent_ = extent;
    setCenter(center_);
    emitViewChanged();
}

void View::clearConstrainExtent()
{
    if (!constrainExtent_.isValid()) {
        return;
    }
    constrainExtent_ = Extent::empty();
    emitViewChanged();
}

void View::setConstrainResolution(bool constrain)
{
    if (constrainResolution_ == constrain) {
        return;
    }
    constrainResolution_ = constrain;
    if (constrainResolution_) {
        setZoom(zoom_);
    }
    emitViewChanged();
}

} // namespace maplite
