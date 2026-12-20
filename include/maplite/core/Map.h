#pragma once

#include "maplite/core/View.h"
#include "maplite/layer/BaseLayer.h"

#include <QObject>
#include <QVector>
#include <memory>

namespace maplite {

class Map : public QObject {
    Q_OBJECT
public:
    explicit Map(QObject* parent = nullptr);

    View* view() const { return view_; }

    void addLayer(std::shared_ptr<layer::BaseLayer> layer);
    bool removeLayer(const QString& id);
    void clearLayers();

    int layerCount() const { return layers_.size(); }
    std::shared_ptr<layer::BaseLayer> layerAt(int index) const;
    std::shared_ptr<layer::BaseLayer> layerById(const QString& id) const;
    QVector<std::shared_ptr<layer::BaseLayer>> layers() const { return layers_; }

    /** Layers sorted by ascending zIndex (stable). */
    QVector<std::shared_ptr<layer::BaseLayer>> layersByZIndex() const;

    std::shared_ptr<layer::TerrainLayer> terrainLayer() const;
    std::shared_ptr<layer::Model3DLayer> model3DLayer() const;

signals:
    void layerAdded(const QString& id);
    void layerRemoved(const QString& id);
    void layersChanged();
    void renderRequest();

private:
    void sortLayers();
    void connectLayer(layer::BaseLayer* layer);

    View* view_ = nullptr;
    QVector<std::shared_ptr<layer::BaseLayer>> layers_;
};

} // namespace maplite
