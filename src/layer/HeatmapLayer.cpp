#include "maplite/layer/HeatmapLayer.h"

#include <algorithm>

namespace maplite {
namespace layer {

void HeatmapLayer::setSource(source::VectorSource* source)
{
    if (source_ == source) return;
    if (source_) disconnect(source_, nullptr, this, nullptr);
    source_ = source;
    if (source_) {
        connect(source_, &source::VectorSource::changed, this, [this]() { emit changed(); });
    }
    emit changed();
}

void HeatmapLayer::setRadiusPx(int px)
{
    const int v = std::clamp(px, 1, 256);
    if (v == radiusPx_) return;
    radiusPx_ = v;
    emit changed();
}

void HeatmapLayer::setBlur(double blur)
{
    const double v = std::clamp(blur, 0.0, 1.0);
    if (std::abs(v - blur_) < 1e-9) return;
    blur_ = v;
    emit changed();
}

void HeatmapLayer::setMaxIntensity(double max)
{
    if (max < 0.0) max = 0.0;
    if (std::abs(max - maxIntensity_) < 1e-9) return;
    maxIntensity_ = max;
    emit changed();
}

void HeatmapLayer::setWeightProperty(const QString& property)
{
    if (weightProperty_ == property) return;
    weightProperty_ = property;
    emit changed();
}

void HeatmapLayer::setWeightFunction(WeightFunction fn)
{
    weightFunction_ = std::move(fn);
    emit changed();
}

void HeatmapLayer::setGradient(const QVector<HeatmapGradientStop>& stops)
{
    gradient_ = stops;
    std::stable_sort(gradient_.begin(), gradient_.end(),
                     [](const HeatmapGradientStop& a, const HeatmapGradientStop& b) {
                         return a.offset < b.offset;
                     });
    emit changed();
}

double HeatmapLayer::resolveWeight(const Feature& feature) const
{
    if (weightFunction_) {
        return std::max(0.0, weightFunction_(feature));
    }
    if (!weightProperty_.isEmpty() && feature.properties().contains(weightProperty_)) {
        bool ok = false;
        const double v = feature.property(weightProperty_).toDouble(&ok);
        if (ok && std::isfinite(v)) return std::max(0.0, v);
    }
    return 1.0;
}

} // namespace layer
} // namespace maplite
