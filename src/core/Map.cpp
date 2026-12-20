#include "maplite/core/Map.h"

#include <algorithm>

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

std::shared_ptr<layer::BaseLayer> Map::layerById(const QString& id) const
{
    for (const auto& layer : layers_) {
        if (layer && layer->id() == id) {
            return layer;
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

} // namespace maplite
