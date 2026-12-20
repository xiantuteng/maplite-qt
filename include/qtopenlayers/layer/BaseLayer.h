#pragma once

#include "qtopenlayers/core/Types.h"
#include "qtopenlayers/source/ModelAsset.h"
#include "qtopenlayers/source/TerrainSource.h"
#include "qtopenlayers/source/VectorSource.h"
#include "qtopenlayers/source/XYZTileSource.h"

#include <QObject>
#include <QString>
#include <QVector>
#include <memory>

namespace ol {
namespace layer {

class BaseLayer : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString id READ id WRITE setId NOTIFY idChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(bool visible READ visible WRITE setVisible NOTIFY visibleChanged)
    Q_PROPERTY(double opacity READ opacity WRITE setOpacity NOTIFY opacityChanged)
    Q_PROPERTY(int zIndex READ zIndex WRITE setZIndex NOTIFY zIndexChanged)
public:
    explicit BaseLayer(QObject* parent = nullptr);
    ~BaseLayer() override = default;

    virtual LayerType layerType() const = 0;

    QString id() const { return id_; }
    void setId(const QString& id);

    QString name() const { return name_; }
    void setName(const QString& name);

    bool visible() const { return visible_; }
    void setVisible(bool visible);

    double opacity() const { return opacity_; }
    void setOpacity(double opacity);

    int zIndex() const { return zIndex_; }
    void setZIndex(int zIndex);

    double minZoom() const { return minZoom_; }
    void setMinZoom(double z) { minZoom_ = z; emit changed(); }

    double maxZoom() const { return maxZoom_; }
    void setMaxZoom(double z) { maxZoom_ = z; emit changed(); }

signals:
    void changed();
    void idChanged();
    void nameChanged();
    void visibleChanged(bool visible);
    void opacityChanged(double opacity);
    void zIndexChanged(int zIndex);

private:
    QString id_;
    QString name_;
    bool visible_ = true;
    double opacity_ = 1.0;
    int zIndex_ = 0;
    double minZoom_ = 0.0;
    double maxZoom_ = 22.0;
};

class TileLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit TileLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Tile; }

    void setSource(source::XYZTileSource* source)
    {
        source_ = source;
        emit changed();
    }
    source::XYZTileSource* source() const { return source_; }

private:
    source::XYZTileSource* source_ = nullptr;
};

class VectorLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit VectorLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Vector; }

    void setSource(source::VectorSource* source)
    {
        source_ = source;
        emit changed();
    }
    source::VectorSource* source() const { return source_; }

private:
    source::VectorSource* source_ = nullptr;
};

class VectorTileLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit VectorTileLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::VectorTile; }
};

class TerrainLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit TerrainLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Terrain; }

    void setTerrainSource(std::shared_ptr<source::TerrainSource> source)
    {
        terrain_ = std::move(source);
        emit changed();
    }
    std::shared_ptr<source::TerrainSource> terrainSource() const { return terrain_; }

    double verticalExaggeration() const { return verticalExaggeration_; }
    void setVerticalExaggeration(double v)
    {
        verticalExaggeration_ = v;
        emit changed();
    }

    TerrainRenderMode renderMode() const { return renderMode_; }
    void setRenderMode(TerrainRenderMode mode)
    {
        renderMode_ = mode;
        emit changed();
    }

private:
    std::shared_ptr<source::TerrainSource> terrain_;
    double verticalExaggeration_ = 1.5;
    TerrainRenderMode renderMode_ = TerrainRenderMode::ImageryDrape;
};

class Model3DLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit Model3DLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Model3D; }

    void addInstance(const source::ModelInstance& instance,
                     std::shared_ptr<source::ModelAsset> asset)
    {
        instances_.push_back(instance);
        assets_.push_back(std::move(asset));
        emit changed();
    }
    void clearInstances()
    {
        instances_.clear();
        assets_.clear();
        emit changed();
    }
    const QVector<source::ModelInstance>& instances() const { return instances_; }
    const QVector<std::shared_ptr<source::ModelAsset>>& assets() const { return assets_; }

private:
    QVector<source::ModelInstance> instances_;
    QVector<std::shared_ptr<source::ModelAsset>> assets_;
};

} // namespace layer
} // namespace ol
