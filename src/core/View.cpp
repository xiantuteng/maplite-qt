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
    const Coordinate constrained = applyCenterConstraints(center);
    if (center_.approximatelyEqual(constrained, 1e-9)) {
        return;
    }
    center_ = constrained;
    emit centerChanged();
    emitViewChanged();
}

void View::setZoom(double zoom)
{
    const double z = clampZoom(applyResolutionConstraint(zoom));
    if (std::abs(z - zoom_) < 1e-12) {
        return;
    }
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
    rotation_ = r;
    emit rotationChanged(rotation_);
    emitViewChanged();
}

void View::setPitch(double pitchDeg)
{
    const double p = clampPitch(pitchDeg);
    if (std::abs(p - pitch_) < 1e-12) {
        return;
    }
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

void View::fitExtent(const Extent& extent, int widthPx, int heightPx, double paddingPx)
{
    if (!extent.isValid() || widthPx <= 0 || heightPx <= 0) {
        return;
    }
    const double pad = std::max(0.0, paddingPx);
    const double w = std::max(1.0, static_cast<double>(widthPx) - 2.0 * pad);
    const double h = std::max(1.0, static_cast<double>(heightPx) - 2.0 * pad);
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
    const double halfW = 0.5 * static_cast<double>(widthPx) * res;
    const double halfH = 0.5 * static_cast<double>(heightPx) * res;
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
