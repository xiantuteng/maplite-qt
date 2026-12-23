#pragma once

#include "maplite/core/Extent.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/layer/HeatmapLayer.h"
#include "maplite/source/VectorSource.h"

#include <QVector>

namespace maplite {
namespace layer {

/** 规则网格风场/矢量场图层（REQ-LAYER-07）。u/v 为场坐标方向分量（东/北）。 */
class WindFieldLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit WindFieldLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::WindField; }

    void setField(int width, int height, const QVector<float>& u, const QVector<float>& v,
                  const Extent& extent, const QString& projection = QStringLiteral("EPSG:3857"));
    bool hasField() const { return width_ > 0 && height_ > 0 && u_.size() == width_ * height_ && v_.size() == width_ * height_; }
    int fieldWidth() const { return width_; }
    int fieldHeight() const { return height_; }
    Extent fieldExtent() const { return extent_; }
    QString projection() const { return projection_; }
    /** 双线性采样风场矢量；越界返回 false。 */
    bool sampleWind(const Coordinate& coord, double* outU, double* outV) const;

    int density() const { return density_; }
    void setDensity(int density);
    double lineLengthPx() const { return lineLengthPx_; }
    void setLineLengthPx(double px);
    double arrowSizePx() const { return arrowSizePx_; }
    void setArrowSizePx(double px);
    void setSpeedRange(double minSpeed, double maxSpeed);
    double minSpeed() const { return minSpeed_; }
    double maxSpeed() const { return maxSpeed_; }
    void setColorStops(const QVector<HeatmapGradientStop>& stops) { colorStops_ = stops; emit changed(); }
    QVector<HeatmapGradientStop> colorStops() const { return colorStops_; }
    void setShowStreamlines(bool enabled) { showStreamlines_ = enabled; emit changed(); }
    bool showStreamlines() const { return showStreamlines_; }
    void setShowArrows(bool enabled) { showArrows_ = enabled; emit changed(); }
    bool showArrows() const { return showArrows_; }
    void setAnimationPhase(double phase) { phase_ = phase; emit changed(); }
    double animationPhase() const { return phase_; }
    void advanceAnimation(double delta) { phase_ += delta; emit changed(); }
    void setAnimationSpeed(double speed) { animationSpeed_ = speed; }
    double animationSpeed() const { return animationSpeed_; }

private:
    int width_ = 0;
    int height_ = 0;
    QVector<float> u_;
    QVector<float> v_;
    Extent extent_;
    QString projection_ = QStringLiteral("EPSG:3857");
    int density_ = 18;
    double lineLengthPx_ = 42.0;
    double arrowSizePx_ = 8.0;
    double minSpeed_ = 0.0;
    double maxSpeed_ = 10.0;
    QVector<HeatmapGradientStop> colorStops_;
    bool showStreamlines_ = true;
    bool showArrows_ = true;
    double phase_ = 0.0;
    double animationSpeed_ = 1.0;
};

} // namespace layer
} // namespace maplite
