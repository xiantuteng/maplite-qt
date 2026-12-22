#pragma once

#include "maplite/core/Types.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/source/ModelAsset.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QObject>
#include <QSet>
#include <QString>
#include <QVector>
#include <memory>

namespace maplite {
namespace source {
class VectorTileSource;
}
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

    void setSource(source::VectorSource* source);
    source::VectorSource* source() const { return source_; }

    void setStyle(const style::Style& style);
    const style::Style& style() const { return style_; }
    /** 多个样式按顺序叠加绘制（类似 OpenLayers Style[]）。 */
    void setStyles(const style::StyleList& styles);
    const style::StyleList& styles() const { return styles_; }
    void setStyleFunction(style::StyleFunction fn);
    const style::StyleFunction& styleFunction() const { return styleFunction_; }
    void setMultiStyleFunction(style::MultiStyleFunction fn);
    const style::MultiStyleFunction& multiStyleFunction() const { return multiStyleFunction_; }
    /** 样式配置版本号（用于贴地矢量纹理缓存失效）。 */
    quint64 styleRevision() const { return styleRevision_; }
    /** 解析要素最终生效的单个样式（兼容旧接口）。 */
    style::Style resolveStyle(const Feature& feature, double resolution) const;
    /** 解析要素最终生效的样式列表（支持要素多样式、图层样式列表与样式函数）。 */
    style::StyleList resolveStyles(const Feature& feature, double resolution) const;

private:
    source::VectorSource* source_ = nullptr;
    style::Style style_;
    style::StyleList styles_;
    style::StyleFunction styleFunction_;
    style::MultiStyleFunction multiStyleFunction_;
    quint64 styleRevision_ = 0;
};

class VectorTileLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit VectorTileLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::VectorTile; }

    void setSource(source::VectorTileSource* source);
    source::VectorTileSource* source() const { return source_; }

private:
    source::VectorTileSource* source_ = nullptr;
};

class LayerGroup : public BaseLayer {
    Q_OBJECT
public:
    explicit LayerGroup(QObject* parent = nullptr);

    LayerType layerType() const override { return LayerType::LayerGroup; }

    /** 添加子图层；拒绝空指针、自身以及会形成祖先环的 LayerGroup。 */
    void addLayer(std::shared_ptr<BaseLayer> layer);
    bool removeLayer(const QString& id);
    void clearLayers();
    int layerCount() const { return layers_.size(); }
    std::shared_ptr<BaseLayer> layerAt(int index) const;
    QVector<std::shared_ptr<BaseLayer>> layers() const { return layers_; }
    /** 本组是否直接或间接包含 `layer`。 */
    bool containsLayer(const BaseLayer* layer) const;

    /** This group's visibility (does not walk parents). */
    bool effectiveVisible() const { return visible(); }
    /** This group's opacity. */
    double effectiveOpacity() const { return opacity(); }

    /** Recursively compute visibility of a descendant considering this group. */
    bool effectiveVisible(const BaseLayer* layer) const;
    /** Recursively compute opacity of a descendant considering this group. */
    double effectiveOpacity(const BaseLayer* layer) const;

private:
    bool findDescendant(const BaseLayer* layer, double parentOpacity, bool parentVisible,
                        double& outOpacity, bool& outVisible) const;
    bool findDescendantImpl(const BaseLayer* layer, double parentOpacity, bool parentVisible,
                            double& outOpacity, bool& outVisible,
                            QSet<const BaseLayer*>& visited) const;
    bool containsLayerImpl(const BaseLayer* layer, QSet<const BaseLayer*>& visited) const;

    QVector<std::shared_ptr<BaseLayer>> layers_;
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
} // namespace maplite
