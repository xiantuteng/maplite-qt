#pragma once

#include "maplite/render/MapCamera.h"

#include <QPainter>

namespace maplite {
class Map;
namespace layer { class GpuPointLayer; }
namespace render {

class GpuPointRenderer {
public:
    /** CPU 回退绘制（用于离屏导出或无 GL 环境）。 */
    static void paintCpu(QPainter& painter, const Map& map, const MapCamera& camera,
                         double opacityMultiplier = 1.0);
    static void paintLayerCpu(QPainter& painter, const layer::GpuPointLayer& layer,
                              const MapCamera& camera, double opacity);
};

} // namespace render
} // namespace maplite
