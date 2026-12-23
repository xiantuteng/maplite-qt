#include "maplite/render/HeatmapRenderer.h"

#include "maplite/core/Map.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/HeatmapLayer.h"

#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <functional>

namespace maplite {
namespace render {
namespace {

QColor defaultColorAt(double t)
{
    struct Stop { double t; QColor c; };
    static const Stop kStops[] = {
        {0.0, QColor(0, 0, 255, 0)}, {0.2, QColor(0, 64, 255, 170)},
        {0.45, QColor(0, 200, 200, 200)}, {0.7, QColor(255, 230, 0, 220)},
        {1.0, QColor(255, 32, 0, 240)}};
    t = std::clamp(t, 0.0, 1.0);
    for (int i = 0; i + 1 < 5; ++i) {
        if (t >= kStops[i].t && t <= kStops[i + 1].t) {
            const double f = (t - kStops[i].t) / std::max(1e-9, kStops[i + 1].t - kStops[i].t);
            const QColor& a = kStops[i].c;
            const QColor& b = kStops[i + 1].c;
            return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * f,
                                    a.greenF() + (b.greenF() - a.greenF()) * f,
                                    a.blueF() + (b.blueF() - a.blueF()) * f,
                                    a.alphaF() + (b.alphaF() - a.alphaF()) * f);
        }
    }
    return kStops[4].c;
}

QColor gradientColorAt(const QVector<layer::HeatmapGradientStop>& stops, double t)
{
    if (stops.isEmpty()) return defaultColorAt(t);
    t = std::clamp(t, 0.0, 1.0);
    if (t <= stops.first().offset) return stops.first().color;
    if (t >= stops.last().offset) return stops.last().color;
    for (int i = 0; i + 1 < stops.size(); ++i) {
        const auto& a = stops.at(i);
        const auto& b = stops.at(i + 1);
        if (t >= a.offset && t <= b.offset) {
            const double f = (t - a.offset) / std::max(1e-9, b.offset - a.offset);
            return QColor::fromRgbF(a.color.redF() + (b.color.redF() - a.color.redF()) * f,
                                    a.color.greenF() + (b.color.greenF() - a.color.greenF()) * f,
                                    a.color.blueF() + (b.color.blueF() - a.color.blueF()) * f,
                                    a.color.alphaF() + (b.color.alphaF() - a.color.alphaF()) * f);
        }
    }
    return stops.last().color;
}

void collectHeatmapLayers(const Map& map, QVector<QPair<layer::HeatmapLayer*, double>>& out,
                          bool parentVisible = true, double parentOpacity = 1.0)
{
    std::function<void(const std::shared_ptr<layer::BaseLayer>&, bool, double)> walk =
        [&](const std::shared_ptr<layer::BaseLayer>& l, bool vis, double op) {
            if (!l || !vis || !l->visible()) return;
            const double opacity = op * std::clamp(l->opacity(), 0.0, 1.0);
            if (l->layerType() == LayerType::LayerGroup) {
                if (auto g = std::dynamic_pointer_cast<layer::LayerGroup>(l)) {
                    for (const auto& child : g->layers()) walk(child, true, opacity);
                }
            } else if (auto* hl = dynamic_cast<layer::HeatmapLayer*>(l.get())) {
                out.append({hl, opacity});
            }
        };
    for (const auto& l : map.layers()) walk(l, parentVisible, parentOpacity);
    Q_UNUSED(out);
}

} // namespace

QImage HeatmapRenderer::render(const layer::HeatmapLayer& layer, const Map& map,
                               const MapCamera& camera, const QSize& viewport)
{
    const int w = std::max(1, viewport.width());
    const int h = std::max(1, viewport.height());
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    if (!layer.source() || !map.view()) return out;
    const double zoom = map.view()->zoom();
    if (zoom < layer.minZoom() || zoom > layer.maxZoom()) return out;
    const int radius = layer.radiusPx();
    if (radius <= 0) return out;
    const int maxR = std::min(radius, 128);
    const double sigma = std::max(0.5, maxR * (0.35 + 0.55 * layer.blur()));
    const double inv2s2 = 1.0 / (2.0 * sigma * sigma);
    QVector<float> density(w * h, 0.0f);
    const QMatrix4x4 vp = camera.viewProjection();
    const Coordinate origin = camera.origin();
    auto addPoint = [&](const Coordinate& coord, double weight) {
        if (weight <= 0.0 || !coord.isFinite()) return;
        const QVector4D clip = vp * QVector4D(static_cast<float>(coord.x - origin.x),
                                              static_cast<float>(coord.y - origin.y), 0.f, 1.f);
        if (std::abs(clip.w()) < 1e-9f) return;
        const double sx = (clip.x() / clip.w() * 0.5 + 0.5) * w;
        const double sy = (1.0 - (clip.y() / clip.w() * 0.5 + 0.5)) * h;
        const int cx = static_cast<int>(std::lround(sx));
        const int cy = static_cast<int>(std::lround(sy));
        if (cx + maxR < 0 || cy + maxR < 0 || cx - maxR >= w || cy - maxR >= h) return;
        for (int y = std::max(0, cy - maxR); y <= std::min(h - 1, cy + maxR); ++y) {
            const double dy = y - sy;
            for (int x = std::max(0, cx - maxR); x <= std::min(w - 1, cx + maxR); ++x) {
                const double dx = x - sx;
                const double d2 = dx * dx + dy * dy;
                if (d2 > static_cast<double>(maxR) * maxR) continue;
                density[y * w + x] += static_cast<float>(weight * std::exp(-d2 * inv2s2));
            }
        }
    };
    for (const auto& f : layer.source()->features()) {
        if (!f || !f->geometry() || f->geometry()->isEmpty()) continue;
        const double weight = layer.resolveWeight(*f);
        if (f->geometry()->type() == GeometryType::Point) {
            addPoint(static_cast<const geom::Point*>(f->geometry().get())->coordinate(), weight);
        } else if (f->geometry()->type() == GeometryType::MultiPoint) {
            for (const Coordinate& c : static_cast<const geom::MultiPoint*>(f->geometry().get())->coordinates()) {
                addPoint(c, weight);
            }
        } else {
            addPoint(f->geometry()->extent().center(), weight);
        }
    }
    double maxVal = layer.maxIntensity();
    if (!(maxVal > 0.0)) {
        for (float v : density) maxVal = std::max(maxVal, static_cast<double>(v));
    }
    if (!(maxVal > 0.0)) return out;
    const auto stops = layer.gradient();
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const double v = density[y * w + x];
            if (v <= 1e-6) continue;
            const double t = std::clamp(v / maxVal, 0.0, 1.0);
            const QColor c = gradientColorAt(stops, t);
            const int alpha = static_cast<int>(std::lround(c.alphaF() * std::clamp(t * 1.4, 0.0, 1.0) * 255.0));
            line[x] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), alpha));
        }
    }
    return out;
}

void HeatmapRenderer::paintLayers(QPainter& painter, const Map& map, const MapCamera& camera,
                                  const QSize& viewport, double opacityMultiplier)
{
    QVector<QPair<layer::HeatmapLayer*, double>> layers;
    std::function<void(const std::shared_ptr<layer::BaseLayer>&, double)> walk =
        [&](const std::shared_ptr<layer::BaseLayer>& l, double op) {
            if (!l || !l->visible()) return;
            const double opacity = op * std::clamp(l->opacity(), 0.0, 1.0);
            if (l->layerType() == LayerType::LayerGroup) {
                if (auto g = std::dynamic_pointer_cast<layer::LayerGroup>(l)) {
                    for (const auto& child : g->layers()) walk(child, opacity);
                }
            } else if (auto* hl = dynamic_cast<layer::HeatmapLayer*>(l.get())) {
                layers.append({hl, opacity});
            }
        };
    for (const auto& l : map.layers()) walk(l, 1.0);
    std::stable_sort(layers.begin(), layers.end(), [](const auto& a, const auto& b) {
        return a.first->zIndex() < b.first->zIndex();
    });
    for (const auto& entry : layers) {
        const QImage img = render(*entry.first, map, camera, viewport);
        painter.save();
        painter.setOpacity(painter.opacity() * entry.second * opacityMultiplier);
        painter.drawImage(0, 0, img);
        painter.restore();
    }
}

} // namespace render
} // namespace maplite
