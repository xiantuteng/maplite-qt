#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/layer/BaseLayer.h"

#include <QColor>
#include <QVector>

namespace maplite {

struct GpuPoint {
    Coordinate coord;
    QColor color = QColor(255, 110, 40, 230);
    float size = 8.0f;
};

/**
 * GPU 批量点图层（REQ-LAYER-05）：MapRenderer 使用 OpenGL 3.3 Core 着色器批量绘制点精灵，
 * 无 GL 环境（如离屏导出）由 CPU 回退路径绘制。
 */
namespace layer {
class GpuPointLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit GpuPointLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::GpuPoint; }

    void addPoint(const GpuPoint& point);
    void addPoints(const QVector<GpuPoint>& points);
    void setPoints(const QVector<GpuPoint>& points);
    void clearPoints();
    const QVector<GpuPoint>& points() const { return points_; }
    int pointCount() const { return points_.size(); }
    void setPointSize(float size);
    float pointSize() const { return pointSize_; }
    void setUsePointSize(bool use) { usePointSize_ = use; emit changed(); }
    bool usePointSize() const { return usePointSize_; }
    void setColor(const QColor& color);
    QColor color() const { return color_; }
    QColor effectiveColor(const GpuPoint& p) const { return p.color.isValid() ? p.color : color_; }
    float effectiveSize(const GpuPoint& p) const { return usePointSize_ ? pointSize_ : p.size; }

private:
    QVector<GpuPoint> points_;
    QColor color_ = QColor(255, 110, 40, 230);
    float pointSize_ = 8.0f;
    bool usePointSize_ = false;
};
} // namespace layer
} // namespace maplite
