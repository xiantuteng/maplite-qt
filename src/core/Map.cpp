#include "maplite/core/Map.h"

#include <QSet>
#include <algorithm>
#include <cmath>
#include <functional>

namespace maplite {

Map::Map(QObject* parent)
    : QObject(parent)
    , view_(new View(this))
{
    connect(view_, &View::viewChanged, this, &Map::renderRequest);
}

void Map::connectLayer(layer::BaseLayer* layer)
{
    if (!layer) {
        return;
    }
    connect(layer, &layer::BaseLayer::changed, this, &Map::renderRequest);
    connect(layer, &layer::BaseLayer::zIndexChanged, this, [this](int) {
        sortLayers();
        emit layersChanged();
        emit renderRequest();
    });
}

void Map::sortLayers()
{
    std::stable_sort(layers_.begin(), layers_.end(),
                     [](const std::shared_ptr<layer::BaseLayer>& a,
                        const std::shared_ptr<layer::BaseLayer>& b) {
                         return a->zIndex() < b->zIndex();
                     });
}

void Map::addLayer(std::shared_ptr<layer::BaseLayer> layer)
{
    if (!layer) {
        return;
    }
    if (layer->id().isEmpty()) {
        layer->setId(QStringLiteral("layer-%1").arg(layers_.size()));
    }
    connectLayer(layer.get());
    layers_.push_back(layer);
    sortLayers();
    emit layerAdded(layer->id());
    emit layersChanged();
    emit renderRequest();
}

bool Map::removeLayer(const QString& id)
{
    for (int i = 0; i < layers_.size(); ++i) {
        if (layers_.at(i) && layers_.at(i)->id() == id) {
            layers_.removeAt(i);
            emit layerRemoved(id);
            emit layersChanged();
            emit renderRequest();
            return true;
        }
    }
    return false;
}

void Map::clearLayers()
{
    if (layers_.isEmpty()) {
        return;
    }
    layers_.clear();
    emit layersChanged();
    emit renderRequest();
}

std::shared_ptr<layer::BaseLayer> Map::layerAt(int index) const
{
    if (index < 0 || index >= layers_.size()) {
        return nullptr;
    }
    return layers_.at(index);
}

namespace {

/** 在图层树中按 id 递归查找，并用 visited 防止组环导致死循环。 */
std::shared_ptr<layer::BaseLayer> findLayerByIdRecursive(
    const std::shared_ptr<layer::BaseLayer>& layer,
    const QString& id,
    QSet<const layer::BaseLayer*>& visited)
{
    if (!layer || visited.contains(layer.get())) {
        return nullptr;
    }
    visited.insert(layer.get());
    if (layer->id() == id) {
        return layer;
    }
    if (auto* group = dynamic_cast<layer::LayerGroup*>(layer.get())) {
        for (const auto& child : group->layers()) {
            auto found = findLayerByIdRecursive(child, id, visited);
            if (found) {
                return found;
            }
        }
    }
    return nullptr;
}

} // namespace

std::shared_ptr<layer::BaseLayer> Map::layerById(const QString& id) const
{
    QSet<const layer::BaseLayer*> visited;
    for (const auto& layer : layers_) {
        auto found = findLayerByIdRecursive(layer, id, visited);
        if (found) {
            return found;
        }
    }
    return nullptr;
}

QVector<std::shared_ptr<layer::BaseLayer>> Map::layersByZIndex() const
{
    return layers_; // already kept sorted
}

std::shared_ptr<layer::TerrainLayer> Map::terrainLayer() const
{
    for (const auto& layer : layers_) {
        if (auto t = std::dynamic_pointer_cast<layer::TerrainLayer>(layer)) {
            return t;
        }
    }
    return nullptr;
}

std::shared_ptr<layer::Model3DLayer> Map::model3DLayer() const
{
    for (const auto& layer : layers_) {
        if (auto m = std::dynamic_pointer_cast<layer::Model3DLayer>(layer)) {
            return m;
        }
    }
    return nullptr;
}

void Map::setViewportSize(int widthPx, int heightPx)
{
    viewportWidth_ = std::max(1, widthPx);
    viewportHeight_ = std::max(1, heightPx);
}

void Map::addOverlay(std::shared_ptr<Overlay> overlay)
{
    if (!overlay) {
        return;
    }
    if (overlay->id().isEmpty()) {
        overlay->setId(QStringLiteral("overlay-%1").arg(overlays_.size()));
    }
    connect(overlay.get(), &Overlay::changed, this, &Map::renderRequest);
    overlays_.push_back(overlay);
    emit overlayAdded(overlay->id());
    emit overlaysChanged();
    emit renderRequest();
}

bool Map::removeOverlay(const QString& id)
{
    for (int i = 0; i < overlays_.size(); ++i) {
        if (overlays_.at(i) && overlays_.at(i)->id() == id) {
            disconnect(overlays_.at(i).get(), nullptr, this, nullptr);
            overlays_.removeAt(i);
            emit overlayRemoved(id);
            emit overlaysChanged();
            emit renderRequest();
            return true;
        }
    }
    return false;
}

void Map::clearOverlays()
{
    if (overlays_.isEmpty()) {
        return;
    }
    for (const auto& overlay : overlays_) {
        if (overlay) {
            disconnect(overlay.get(), nullptr, this, nullptr);
        }
    }
    overlays_.clear();
    emit overlaysChanged();
    emit renderRequest();
}

std::shared_ptr<Overlay> Map::overlayById(const QString& id) const
{
    for (const auto& o : overlays_) {
        if (o && o->id() == id) {
            return o;
        }
    }
    return nullptr;
}

void Map::addInteraction(std::shared_ptr<Interaction> interaction)
{
    if (!interaction) {
        return;
    }
    interaction->setMap(this);
    interactions_.push_back(interaction);
    emit interactionsChanged();
}

bool Map::removeInteraction(Interaction* interaction)
{
    if (!interaction) {
        return false;
    }
    for (int i = 0; i < interactions_.size(); ++i) {
        if (interactions_.at(i).get() == interaction) {
            interactions_.at(i)->setMap(nullptr);
            interactions_.removeAt(i);
            emit interactionsChanged();
            return true;
        }
    }
    return false;
}

void Map::clearInteractions()
{
    if (interactions_.isEmpty()) {
        return;
    }
    for (auto& i : interactions_) {
        if (i) {
            i->setMap(nullptr);
        }
    }
    interactions_.clear();
    emit interactionsChanged();
}

void Map::addControl(std::shared_ptr<Control> control)
{
    if (!control) {
        return;
    }
    if (control->id().isEmpty()) {
        control->setId(QStringLiteral("control-%1").arg(controls_.size()));
    }
    connect(control.get(), &Control::changed, this, &Map::renderRequest);
    controls_.push_back(control);
    emit controlsChanged();
    emit renderRequest();
}

bool Map::removeControl(const QString& id)
{
    for (int i = 0; i < controls_.size(); ++i) {
        if (controls_.at(i) && controls_.at(i)->id() == id) {
            disconnect(controls_.at(i).get(), nullptr, this, nullptr);
            controls_.removeAt(i);
            emit controlsChanged();
            emit renderRequest();
            return true;
        }
    }
    return false;
}

void Map::clearControls()
{
    if (controls_.isEmpty()) {
        return;
    }
    for (const auto& control : controls_) {
        if (control) {
            disconnect(control.get(), nullptr, this, nullptr);
        }
    }
    controls_.clear();
    emit controlsChanged();
    emit renderRequest();
}

std::shared_ptr<Control> Map::controlById(const QString& id) const
{
    for (const auto& c : controls_) {
        if (c && c->id() == id) {
            return c;
        }
    }
    return nullptr;
}

Coordinate Map::getCoordinateFromPixel(const QPointF& pixel) const
{
    if (pixelCoordinateResolver_) {
        Coordinate resolved;
        if (pixelCoordinateResolver_(pixel, &resolved) && resolved.isValid()) {
            return resolved;
        }
    }
    const double w = static_cast<double>(std::max(1, viewportWidth_));
    const double h = static_cast<double>(std::max(1, viewportHeight_));
    const double res = view_->resolution();
    const double rot = view_->rotation();
    const double dx = pixel.x() - w * 0.5;
    const double dy = h * 0.5 - pixel.y();
    const double cosR = std::cos(rot);
    const double sinR = std::sin(rot);
    const double mx = dx * cosR + dy * sinR;
    const double my = -dx * sinR + dy * cosR;
    const Coordinate c = view_->center();
    return Coordinate(c.x + mx * res, c.y + my * res);
}

QPointF Map::getPixelFromCoordinate(const Coordinate& coordinate) const
{
    const double w = static_cast<double>(std::max(1, viewportWidth_));
    const double h = static_cast<double>(std::max(1, viewportHeight_));
    const double res = view_->resolution();
    const double rot = view_->rotation();
    const Coordinate c = view_->center();
    const double mx = (coordinate.x - c.x) / res;
    const double my = (coordinate.y - c.y) / res;
    const double cosR = std::cos(rot);
    const double sinR = std::sin(rot);
    const double dx = mx * cosR - my * sinR;
    const double dy = mx * sinR + my * cosR;
    return QPointF(w * 0.5 + dx, h * 0.5 - dy);
}

void Map::collectVectorLayers(const std::shared_ptr<layer::BaseLayer>& layer,
                              QVector<layer::VectorLayer*>& out) const
{
    QSet<const layer::BaseLayer*> visited;
    std::function<void(const std::shared_ptr<layer::BaseLayer>&)> walk =
        [&](const std::shared_ptr<layer::BaseLayer>& node) {
            if (!node || visited.contains(node.get())) {
                return;
            }
            visited.insert(node.get());
            if (auto* vl = dynamic_cast<layer::VectorLayer*>(node.get())) {
                out.push_back(vl);
                return;
            }
            if (auto* group = dynamic_cast<layer::LayerGroup*>(node.get())) {
                if (!group->visible()) {
                    return;
                }
                for (const auto& child : group->layers()) {
                    walk(child);
                }
            }
        };
    walk(layer);
}

QVector<std::shared_ptr<Feature>> Map::getFeaturesAtPixel(const QPointF& pixel, double tolerancePx) const
{
    QVector<std::shared_ptr<Feature>> hits;
    Coordinate coord = getCoordinateFromPixel(pixel);
    const proj::Projection projInfo =
        proj::ProjectionRegistry::instance().get(view_->projectionCode());
    const Extent projExtent = projInfo.extent();
    if (projInfo.canWrapX() && projExtent.isValid() && projExtent.width() > 0.0) {
        const double span = projExtent.width();
        double rel = std::fmod(coord.x - projExtent.minX, span);
        if (rel < 0.0) {
            rel += span;
        }
        coord.x = projExtent.minX + rel;
    }
    const double tol = std::max(0.0, tolerancePx) * view_->resolution();

    QVector<layer::VectorLayer*> vectorLayers;
    const auto ordered = layersByZIndex();
    for (int i = ordered.size() - 1; i >= 0; --i) {
        collectVectorLayers(ordered.at(i), vectorLayers);
    }

    for (layer::VectorLayer* vl : vectorLayers) {
        if (!vl || !vl->visible() || !vl->source()) {
            continue;
        }
        for (const auto& f : vl->source()->features()) {
            if (!f || !f->geometry() || f->geometry()->isEmpty()) {
                continue;
            }
            const Coordinate closest = f->geometry()->closestPoint(coord);
            // 空几何 closestPoint 为 NaN，跳过以免任意点击被误命中。
            if (!closest.isValid()) {
                continue;
            }
            double featureTol = tol;
            const GeometryType gt = f->geometry()->type();
            if (gt == GeometryType::Point || gt == GeometryType::MultiPoint) {
                // 显式点符号按符号半径扩大命中范围（圆/规则符号/图标尺寸）。
                double symbolPx = 0.0;
                const style::StyleList styles = vl->resolveStyles(*f, view_->resolution());
                for (const style::Style& st : styles) {
                    if (st.icon) {
                        const style::IconStyle& ic = *st.icon;
                        const double disp = std::hypot(ic.displacement.x(), ic.displacement.y());
                        if (ic.imgSize.width() > 0.0 && ic.imgSize.height() > 0.0) {
                            symbolPx = std::max(symbolPx,
                                0.5 * std::hypot(ic.imgSize.width(), ic.imgSize.height())
                                    * std::max(0.0, static_cast<double>(ic.scale)) + disp);
                        } else {
                            symbolPx = std::max(symbolPx, 12.0 + disp);
                        }
                    } else if (st.regularShape) {
                        const style::RegularShapeStyle& rs = *st.regularShape;
                        const double r = std::max(std::abs(static_cast<double>(rs.radius)),
                                                  std::abs(static_cast<double>(rs.radius2)))
                            * std::max(0.0, static_cast<double>(rs.scale));
                        const double disp = std::hypot(rs.displacement.x(), rs.displacement.y());
                        symbolPx = std::max(symbolPx, r + disp);
                    } else if (st.circle) {
                        const double disp = std::hypot(st.circle->displacement.x(),
                                                       st.circle->displacement.y());
                        symbolPx = std::max(symbolPx,
                            std::abs(static_cast<double>(st.circle->radius)) + disp);
                    }
                }
                if (symbolPx > 0.0) {
                    featureTol = std::max(featureTol, symbolPx * view_->resolution());
                }
            }
            if (coord.distance2D(closest) <= featureTol + 1e-9) {
                hits.push_back(f);
            }
        }
    }
    return hits;
}

bool Map::hasFeatureAtPixel(const QPointF& pixel, double tolerancePx) const
{
    return !getFeaturesAtPixel(pixel, tolerancePx).isEmpty();
}

} // namespace maplite
