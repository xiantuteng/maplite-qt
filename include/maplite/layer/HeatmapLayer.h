#pragma once

#include "maplite/core/Extent.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/source/VectorSource.h"

#include <QColor>
#include <QPointer>
#include <QVector>

namespace maplite {
namespace layer {

/** 热力图色标（位置 0..1）。 */
struct HeatmapGradientStop {
    double offset = 0.0;
    QColor color;
};

/** 热力图图层（REQ-LAYER-04）：基于点要素密度生成连续热力渲染。 */
class HeatmapLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit HeatmapLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Heatmap; }

    void setSource(source::VectorSource* source);
    source::VectorSource* source() const { return source_.data(); }

    int radiusPx() const { return radiusPx_; }
    void setRadiusPx(int px);
    double blur() const { return blur_; }
    void setBlur(double blur);
    double maxIntensity() const { return maxIntensity_; }
    /** <=0 表示自动按当前最大值归一化。 */
    void setMaxIntensity(double max);
    QString weightProperty() const { return weightProperty_; }
    void setWeightProperty(const QString& property);
    using WeightFunction = std::function<double(const Feature&)>;
    void setWeightFunction(WeightFunction fn);
    const WeightFunction& weightFunction() const { return weightFunction_; }
    void setGradient(const QVector<HeatmapGradientStop>& stops);
    QVector<HeatmapGradientStop> gradient() const { return gradient_; }

    double resolveWeight(const Feature& feature) const;

private:
    QPointer<source::VectorSource> source_;
    int radiusPx_ = 30;
    double blur_ = 0.5;
    double maxIntensity_ = 0.0;
    QString weightProperty_ = QStringLiteral("weight");
    WeightFunction weightFunction_;
    QVector<HeatmapGradientStop> gradient_;
};

} // namespace layer
} // namespace maplite
