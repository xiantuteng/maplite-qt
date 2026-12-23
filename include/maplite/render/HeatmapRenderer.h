#pragma once

#include "maplite/core/Extent.h"
#include "maplite/render/MapCamera.h"

#include <QImage>
#include <QPainter>
#include <QSize>

namespace maplite {
class Map;
namespace layer { class HeatmapLayer; }
namespace render {

/** CPU 热力密度渲染器（REQ-LAYER-04）。 */
class HeatmapRenderer {
public:
    /** 渲染单个热力图图层到指定逻辑视口大小的 ARGB 图像。 */
    static QImage render(const layer::HeatmapLayer& layer, const Map& map, const MapCamera& camera,
                         const QSize& viewport);
    /** 按图层栈顺序绘制所有可见热力图图层（供 MapWidget/导出复用）。 */
    static void paintLayers(QPainter& painter, const Map& map, const MapCamera& camera,
                            const QSize& viewport, double opacityMultiplier = 1.0);
};

} // namespace render
} // namespace maplite
