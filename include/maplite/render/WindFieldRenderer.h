#pragma once

#include "maplite/render/MapCamera.h"

#include <QImage>
#include <QPainter>
#include <QSize>

namespace maplite {
class Map;
namespace layer { class WindFieldLayer; }
namespace render {

/** 风场/矢量场渲染器（REQ-LAYER-07）：流线与箭头可视化。 */
class WindFieldRenderer {
public:
    static QImage render(const layer::WindFieldLayer& layer, const Map& map,
                         const MapCamera& camera, const QSize& viewport);
    static void paintLayers(QPainter& painter, const Map& map, const MapCamera& camera,
                            const QSize& viewport, double opacityMultiplier = 1.0);
};

} // namespace render
} // namespace maplite
