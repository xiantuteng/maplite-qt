#include "maplite/control/Control.h"
#include "maplite/core/Projection.h"

#include <algorithm>
#include <cmath>

namespace maplite {
namespace {

double niceNumber(double value)
{
    if (!(value > 0.0) || !std::isfinite(value)) {
        return 1.0;
    }
    // 对 log10 / pow 的舍入误差加容差，避免 50 被误判成 2×10。
    const double exp = std::floor(std::log10(value) + 1e-12);
    const double base = std::pow(10.0, exp);
    const double frac = value / base;
    double nice = 1.0;
    if (frac + 1e-12 >= 5.0) {
        nice = 5.0;
    } else if (frac + 1e-12 >= 2.0) {
        nice = 2.0;
    }
    return nice * base;
}

double metersPerMapUnit(const Coordinate& center, const QString& projectionCode)
{
    const proj::Projection proj = proj::ProjectionRegistry::instance().get(projectionCode);
    if (proj.isValid() && proj.units().compare(QStringLiteral("degrees"), Qt::CaseInsensitive) == 0) {
        constexpr double kMetersPerDegree = proj::kEarthRadius * proj::kPi / 180.0;
        const Coordinate ll = (projectionCode.compare(QStringLiteral("EPSG:4326"), Qt::CaseInsensitive) == 0)
            ? center
            : proj::transform(center, projectionCode, QStringLiteral("EPSG:4326"));
        return kMetersPerDegree * std::max(0.01, std::cos(ll.y * proj::kPi / 180.0));
    }
    // Web Mercator meters are inflated by 1/cos(lat); convert to ground meters.
    const Coordinate ll = proj::toLonLat(
        projectionCode.compare(QStringLiteral("EPSG:3857"), Qt::CaseInsensitive) == 0
            ? center
            : proj::transform(center, projectionCode, QStringLiteral("EPSG:3857")));
    if (projectionCode.compare(QStringLiteral("EPSG:3857"), Qt::CaseInsensitive) == 0) {
        return std::max(0.01, std::cos(ll.y * proj::kPi / 180.0));
    }
    return 1.0;
}

} // namespace

Control::Control(QObject* parent)
    : QObject(parent)
{
}

void Control::setId(const QString& id)
{
    if (id_ == id) {
        return;
    }
    id_ = id;
    emit idChanged();
    emit changed();
}

void Control::setVisible(bool visible)
{
    if (visible_ == visible) {
        return;
    }
    visible_ = visible;
    emit visibleChanged(visible_);
    emit changed();
}

void Control::setPosition(ControlPosition position)
{
    if (position_ == position) {
        return;
    }
    position_ = position;
    emit changed();
}

ScaleLineControl::ScaleLineControl(QObject* parent)
    : Control(parent)
{
    setId(QStringLiteral("scale-line"));
}

void ScaleLineControl::setUnits(ScaleLineUnits units)
{
    if (units_ == units) {
        return;
    }
    units_ = units;
    emit changed();
}

void ScaleLineControl::setMaxWidthPx(double px)
{
    maxWidthPx_ = std::max(10.0, px);
    emit changed();
}

ScaleLineResult ScaleLineControl::compute(const View& view) const
{
    return calculate(view.resolution(), view.center(), view.projectionCode(), units_, maxWidthPx_);
}

ScaleLineResult ScaleLineControl::calculate(double resolution,
                                            const Coordinate& center,
                                            const QString& projectionCode,
                                            ScaleLineUnits units,
                                            double maxWidthPx)
{
    ScaleLineResult out;
    if (!(resolution > 0.0) || !(maxWidthPx > 0.0)) {
        return out;
    }
    const double groundMetersPerPx = resolution * metersPerMapUnit(center, projectionCode);
    const double maxMeters = groundMetersPerPx * maxWidthPx;

    if (units == ScaleLineUnits::Imperial) {
        constexpr double kFeetPerMeter = 3.280839895;
        constexpr double kFeetPerMile = 5280.0;
        const double maxFeet = maxMeters * kFeetPerMeter;
        if (maxFeet >= kFeetPerMile) {
            const double miles = niceNumber(maxFeet / kFeetPerMile);
            out.count = miles;
            out.suffix = QStringLiteral("mi");
            out.widthPx = (miles * kFeetPerMile / kFeetPerMeter) / groundMetersPerPx;
        } else {
            const double feet = niceNumber(maxFeet);
            out.count = feet;
            out.suffix = QStringLiteral("ft");
            out.widthPx = (feet / kFeetPerMeter) / groundMetersPerPx;
        }
    } else {
        if (maxMeters >= 1000.0) {
            const double km = niceNumber(maxMeters / 1000.0);
            out.count = km;
            out.suffix = QStringLiteral("km");
            out.widthPx = (km * 1000.0) / groundMetersPerPx;
        } else {
            const double meters = niceNumber(maxMeters);
            out.count = meters;
            out.suffix = QStringLiteral("m");
            if (maxMeters < 1.0) {
                const double mm = niceNumber(maxMeters * 1000.0);
                out.count = mm;
                out.suffix = QStringLiteral("mm");
                out.widthPx = (mm / 1000.0) / groundMetersPerPx;
            } else {
                out.widthPx = meters / groundMetersPerPx;
            }
        }
    }
    out.label = QStringLiteral("%1 %2").arg(out.count, 0, 'g', 8).arg(out.suffix);
    return out;
}

} // namespace maplite
