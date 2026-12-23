#include "maplite/render/WindFieldRenderer.h"

#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/layer/WindFieldLayer.h"

#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <functional>

namespace maplite {
namespace render {
namespace {

QColor colorForSpeed(const layer::WindFieldLayer& layer, double speed)
{
    const auto stops = layer.colorStops();
    const double t = layer.maxSpeed() > layer.minSpeed()
        ? std::clamp((speed - layer.minSpeed()) / (layer.maxSpeed() - layer.minSpeed()), 0.0, 1.0)
        : 0.0;
    if (stops.isEmpty()) {
        return QColor::fromRgbF(static_cast<float>(0.2 + t * 0.8),
                                static_cast<float>(0.8 - std::abs(t - 0.5) * 0.8),
                                static_cast<float>(1.0 - t * 0.8));
    }
    if (t <= stops.first().offset) return stops.first().color;
    if (t >= stops.last().offset) return stops.last().color;
    for (int i = 0; i + 1 < stops.size(); ++i) {
        if (t >= stops.at(i).offset && t <= stops.at(i + 1).offset) {
            const double f = (t - stops.at(i).offset)
                / std::max(1e-9, stops.at(i + 1).offset - stops.at(i).offset);
            const QColor& a = stops.at(i).color;
            const QColor& b = stops.at(i + 1).color;
            return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * f,
                                    a.greenF() + (b.greenF() - a.greenF()) * f,
                                    a.blueF() + (b.blueF() - a.blueF()) * f,
                                    a.alphaF() + (b.alphaF() - a.alphaF()) * f);
        }
    }
    return stops.last().color;
}

} // namespace

QImage WindFieldRenderer::render(const layer::WindFieldLayer& layer, const Map& map,
                                 const MapCamera& camera, const QSize& viewport)
{
    const int w = std::max(1, viewport.width());
    const int h = std::max(1, viewport.height());
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    if (!layer.hasField() || !map.view()) return out;
    const double zoom = map.view()->zoom();
    if (zoom < layer.minZoom() || zoom > layer.maxZoom()) return out;
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QMatrix4x4 vp = camera.viewProjection();
    const Coordinate origin = camera.origin();
    const QString viewProj = map.view()->projectionCode();
    const QString fieldProj = layer.projection();
    auto toView = [&](const Coordinate& c) {
        if (fieldProj.compare(viewProj, Qt::CaseInsensitive) == 0) return c;
        return proj::transform(c, fieldProj, viewProj);
    };
    auto project = [&](const Coordinate& viewCoord, QPointF* outPt) {
        const QVector4D clip = vp * QVector4D(static_cast<float>(viewCoord.x - origin.x),
                                              static_cast<float>(viewCoord.y - origin.y), 0.f, 1.f);
        if (std::abs(clip.w()) < 1e-9f) return false;
        const float nx = clip.x() / clip.w();
        const float ny = clip.y() / clip.w();
        *outPt = QPointF((nx * 0.5 + 0.5) * w, (1.0 - (ny * 0.5 + 0.5)) * h);
        return true;
    };
    Extent vis = map.view()->calculateExtent(w, h);
    if (fieldProj.compare(viewProj, Qt::CaseInsensitive) != 0) {
        vis = proj::transformExtent(vis, viewProj, fieldProj);
    }
    const Extent fieldExt = layer.fieldExtent();
    const Extent drawExt(std::max(vis.minX, fieldExt.minX), std::max(vis.minY, fieldExt.minY),
                         std::min(vis.maxX, fieldExt.maxX), std::min(vis.maxY, fieldExt.maxY));
    if (!drawExt.isValid() || drawExt.isEmpty()) return out;

    const int N = layer.density();
    const double worldStep = map.view()->resolution() * std::max(4.0, layer.lineLengthPx() / 8.0);
    for (int iy = 0; iy < N; ++iy) {
        for (int ix = 0; ix < N; ++ix) {
            const double fx = (ix + 0.5) / N;
            const double fy = (iy + 0.5) / N;
            Coordinate seed(drawExt.minX + fx * drawExt.width(),
                            drawExt.maxY - fy * drawExt.height());
            double u = 0.0, v = 0.0;
            if (!layer.sampleWind(seed, &u, &v)) continue;
            const double speed = std::hypot(u, v);
            if (speed < 1e-9) continue;
            const QColor color = colorForSpeed(layer, speed);
            const double phase = layer.animationPhase();
            // 流线：从种子点沿场方向积分若干步。
            if (layer.showStreamlines()) {
                p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap));
                QPainterPath path;
                Coordinate cur = seed;
                QPointF prevPt;
                bool hasPrev = false;
                for (int step = 0; step < 6; ++step) {
                    double su = 0.0, sv = 0.0;
                    if (!layer.sampleWind(cur, &su, &sv)) break;
                    const double sp = std::hypot(su, sv);
                    if (sp < 1e-9) break;
                    const double wobble = 1.0 + 0.15 * std::sin(phase + ix * 0.7 + iy * 0.5 + step);
                    const double dx = su / sp * worldStep * wobble;
                    const double dy = sv / sp * worldStep * wobble;
                    const Coordinate viewCur = toView(cur);
                    const Coordinate viewNext = toView(Coordinate(cur.x + dx, cur.y + dy));
                    QPointF pt;
                    const bool ok = project(viewNext, &pt) && project(viewCur, &prevPt);
                    if (!ok) break;
                    if (!hasPrev) {
                        path.moveTo(prevPt);
                        hasPrev = true;
                    }
                    path.lineTo(pt);
                    cur = Coordinate(cur.x + dx, cur.y + dy);
                }
                p.drawPath(path);
            }
            // 箭头
            if (layer.showArrows()) {
                const Coordinate seedView = toView(seed);
                const double unit = std::max(1e-9, std::hypot(seedView.x, seedView.y));
                const double arrowWorld = map.view()->resolution() * layer.arrowSizePx() * 1.6;
                const Coordinate tipWorld = toView(Coordinate(
                    seed.x + u / std::max(1e-9, speed) * (arrowWorld / std::max(1e-12, map.view()->resolution())) * 1.0,
                    seed.y + v / std::max(1e-9, speed) * (arrowWorld / std::max(1e-12, map.view()->resolution())) * 1.0));
                QPointF p0, p1;
                if (project(seedView, &p0) && project(tipWorld, &p1)) {
                    p.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap));
                    p.drawLine(p0, p1);
                    const QPointF d = p1 - p0;
                    const double len = std::hypot(d.x(), d.y());
                    if (len > 2.0) {
                        const QPointF n(-d.y() / len, d.x() / len);
                        QPolygonF head;
                        head << p1 << p1 - d / len * layer.arrowSizePx() + n * layer.arrowSizePx() * 0.5
                             << p1 - d / len * layer.arrowSizePx() - n * layer.arrowSizePx() * 0.5;
                        p.setBrush(color);
                        p.drawPolygon(head);
                    }
                }
                Q_UNUSED(unit);
            }
        }
    }
    p.end();
    return out;
}

void WindFieldRenderer::paintLayers(QPainter& painter, const Map& map, const MapCamera& camera,
                                    const QSize& viewport, double opacityMultiplier)
{
    QVector<QPair<layer::WindFieldLayer*, double>> layers;
    std::function<void(const std::shared_ptr<layer::BaseLayer>&, double)> walk =
        [&](const std::shared_ptr<layer::BaseLayer>& l, double op) {
            if (!l || !l->visible()) return;
            const double opacity = op * std::clamp(l->opacity(), 0.0, 1.0);
            if (l->layerType() == LayerType::LayerGroup) {
                if (auto g = std::dynamic_pointer_cast<layer::LayerGroup>(l)) {
                    for (const auto& child : g->layers()) walk(child, opacity);
                }
            } else if (auto* wl = dynamic_cast<layer::WindFieldLayer*>(l.get())) {
                layers.append({wl, opacity});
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
