#include "maplite/render/GpuPointRenderer.h"

#include "maplite/core/Map.h"
#include "maplite/layer/GpuPointLayer.h"
#include "maplite/render/VectorStyleRenderer.h"

#include <QVector>
#include <algorithm>
#include <cmath>
#include <functional>

namespace maplite {
namespace render {

void GpuPointRenderer::paintLayerCpu(QPainter& painter, const layer::GpuPointLayer& layer,
                                     const MapCamera& camera, double opacity)
{
    if (opacity <= 0.0) return;
    const QSize vp = camera.viewportSize();
    for (const GpuPoint& pt : layer.points()) {
        QPointF px;
        if (!VectorStyleRenderer::projectPoint(pt.coord, camera.origin(), camera.viewProjection(),
                                               vp, &px)) {
            continue;
        }
        QColor c = layer.effectiveColor(pt);
        const double size = std::max(1.0, static_cast<double>(layer.effectiveSize(pt)));
        c.setAlphaF(std::clamp(c.alphaF() * opacity, 0.0, 1.0));
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(c);
        painter.drawEllipse(px, size * 0.5, size * 0.5);
        painter.restore();
    }
}

void GpuPointRenderer::paintCpu(QPainter& painter, const Map& map, const MapCamera& camera,
                                double opacityMultiplier)
{
    if (!map.view()) return;
    const QSize vp = camera.viewportSize();
    if (vp.width() <= 0 || vp.height() <= 0) return;
    const double zoom = map.view()->zoom();
    const double res = map.view()->resolution();
    struct Entry { layer::GpuPointLayer* layer; double opacity; };
    QVector<Entry> entries;
    std::function<void(const std::shared_ptr<layer::BaseLayer>&, double)> walk =
        [&](const std::shared_ptr<layer::BaseLayer>& l, double op) {
            if (!l || !l->visible()) return;
            const double opacity = op * std::clamp(l->opacity(), 0.0, 1.0);
            if (l->layerType() == LayerType::LayerGroup) {
                if (auto g = std::dynamic_pointer_cast<layer::LayerGroup>(l)) {
                    for (const auto& c : g->layers()) walk(c, opacity);
                }
            } else if (auto* pl = dynamic_cast<layer::GpuPointLayer*>(l.get())) {
                entries.append({pl, opacity});
            }
        };
    for (const auto& l : map.layers()) walk(l, 1.0);
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.layer->zIndex() < b.layer->zIndex();
    });
    Q_UNUSED(res);
    for (const Entry& e : entries) {
        if (zoom < e.layer->minZoom() || zoom > e.layer->maxZoom()) continue;
        const double op = e.opacity * opacityMultiplier;
        if (op <= 0.0) continue;
        paintLayerCpu(painter, *e.layer, camera, op);
    }
}

} // namespace render
} // namespace maplite
