#pragma once

#include "maplite/core/Extent.h"
#include "maplite/core/Types.h"
#include "maplite/geom/Geometry.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/source/ModelAsset.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/Tiles3D/Tile3DTraversal.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QObject>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QVector>
#include <algorithm>
#include <functional>
#include <memory>

class QPainter;

class QRectF;

namespace maplite {
namespace render {
struct VectorStyleRenderContext;
}
namespace style {
class MapboxStyle;
}
namespace source {
class VectorTileSource;
class Tile3DSource;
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

    // ---- 图层裁剪/范围限制（REQ-LAYER-02）--------------------------------
    /** 地图坐标多边形裁剪（面几何，可含洞）；空指针清除。 */
    void setClipGeometry(std::shared_ptr<geom::Geometry> clip);
    const std::shared_ptr<geom::Geometry>& clipGeometry() const { return clipGeometry_; }
    void clearClipGeometry() { setClipGeometry(nullptr); }
    /** 限制图层可见/可命中范围（空 Extent 清除）。 */
    void setExtentLimit(const Extent& extent);
    const Extent& extentLimit() const { return extentLimit_; }
    void clearExtentLimit();
    /** 视口归一化裁剪矩形（0..1，用于卷帘/矩形裁剪）；空矩形清除。 */
    void setViewportClip(const QRectF& normalizedClip);
    const QRectF& viewportClip() const { return viewportClip_; }
    void clearViewportClip() { setViewportClip(QRectF()); }
    bool allowsCoordinate(const Coordinate& coordinate) const;
    bool allowsExtent(const Extent& extent) const;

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
    std::shared_ptr<geom::Geometry> clipGeometry_;
    Extent extentLimit_ = Extent::empty();
    QRectF viewportClip_;
};

class TileLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit TileLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Tile; }

    /** 绑定任意通用瓦片数据源（推荐；XYZ/矢量瓦片/影像等统一入口）。 */
    void setTileSource(source::TileSource* source)
    {
        source_ = source;
        emit changed();
    }
    source::TileSource* tileSource() const { return source_; }

    /** 兼容旧接口：绑定 XYZ 瓦片源。 */
    void setSource(source::XYZTileSource* source)
    {
        source_ = source;
        emit changed();
    }
    /** 兼容旧接口：仅当底层源为 XYZTileSource 时返回，否则返回 nullptr。 */
    source::XYZTileSource* source() const
    {
        return dynamic_cast<source::XYZTileSource*>(source_);
    }

private:
    source::TileSource* source_ = nullptr;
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
    /** 要素过滤（REQ-STYLE-01）：返回 false 的要素不渲染且不参与命中测试。 */
    using FeatureFilter = std::function<bool(const Feature&, double resolution)>;
    void setFilter(FeatureFilter filter);
    const FeatureFilter& filter() const { return filter_; }
    bool acceptsFeature(const Feature& feature, double resolution) const;
    /** 自定义命中测试（REQ-INT-06）：返回 true 表示命中；参数为要素、查询坐标（地图投影）与容差。 */
    using CustomHitTest = std::function<bool(const Feature& feature, const Coordinate& coord,
                                             double toleranceMapUnits)>;
    void setCustomHitTest(CustomHitTest fn);
    const CustomHitTest& customHitTest() const { return customHitTest_; }
    /** 自定义要素渲染回调（REQ-STYLE-05）：设置后替代内置样式渲染该图层要素。 */
    using CustomFeatureRenderer = std::function<void(QPainter& painter, const Feature& feature,
                                                      const render::VectorStyleRenderContext& ctx,
                                                      double opacity)>;
    void setCustomFeatureRenderer(CustomFeatureRenderer fn);
    const CustomFeatureRenderer& customFeatureRenderer() const { return customRenderer_; }

private:
    source::VectorSource* source_ = nullptr;
    style::Style style_;
    style::StyleList styles_;
    style::StyleFunction styleFunction_;
    style::MultiStyleFunction multiStyleFunction_;
    FeatureFilter filter_;
    CustomHitTest customHitTest_;
    CustomFeatureRenderer customRenderer_;
    quint64 styleRevision_ = 0;
};

class VectorTileLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit VectorTileLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::VectorTile; }

    void setSource(source::VectorTileSource* source);
    source::VectorTileSource* source() const { return source_; }

    /** 样式配置（与 VectorLayer 同语义：多样式叠加、样式函数、要素级覆盖）。 */
    void setStyle(const style::Style& style);
    const style::Style& style() const { return style_; }
    void setStyles(const style::StyleList& styles);
    const style::StyleList& styles() const { return styles_; }
    void setStyleFunction(style::StyleFunction fn);
    const style::StyleFunction& styleFunction() const { return styleFunction_; }
    void setMultiStyleFunction(style::MultiStyleFunction fn);
    const style::MultiStyleFunction& multiStyleFunction() const { return multiStyleFunction_; }
    quint64 styleRevision() const { return styleRevision_; }
    style::Style resolveStyle(const Feature& feature, double resolution) const;
    style::StyleList resolveStyles(const Feature& feature, double resolution) const;
    /** Mapbox/MapLibre 样式（REQ-STYLE-04）：设置后矢量瓦片按该样式渲染。 */
    void setMapboxStyle(std::shared_ptr<const style::MapboxStyle> style);
    std::shared_ptr<const style::MapboxStyle> mapboxStyle() const { return mapboxStyle_; }
    /** 从 style.json 设置 Mapbox 样式。 */
    bool setMapboxStyleJson(const QByteArray& json, QString* error = nullptr);
    using FeatureFilter = std::function<bool(const Feature&, double resolution)>;
    void setFilter(FeatureFilter filter);
    const FeatureFilter& filter() const { return filter_; }
    bool acceptsFeature(const Feature& feature, double resolution) const;

private:
    source::VectorTileSource* source_ = nullptr;
    style::Style style_;
    style::StyleList styles_;
    style::StyleFunction styleFunction_;
    style::MultiStyleFunction multiStyleFunction_;
    FeatureFilter filter_;
    std::shared_ptr<const style::MapboxStyle> mapboxStyle_;
    quint64 styleRevision_ = 0;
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

class Tile3DLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit Tile3DLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Tile3D; }

    void setSource(source::Tile3DSource* source);
    source::Tile3DSource* source() const { return source_; }

    void setAnchor(double lonDeg, double latDeg, double heightM = 0.0);
    bool hasAnchor() const { return anchorSet_; }
    double anchorLon() const { return anchorLon_; }
    double anchorLat() const { return anchorLat_; }
    double anchorHeight() const { return anchorHeight_; }

    bool useGlobePlacement() const { return useGlobePlacement_; }
    void setUseGlobePlacement(bool enabled) { useGlobePlacement_ = enabled; emit changed(); }

    int maxScreenSpaceError() const { return maxScreenSpaceError_; }
    void setMaxScreenSpaceError(int px) { maxScreenSpaceError_ = std::max(1, px); emit changed(); }
    int maxVisibleTiles() const { return maxVisibleTiles_; }
    void setMaxVisibleTiles(int n) { maxVisibleTiles_ = std::max(1, n); emit changed(); }
    float pointSize() const { return pointSize_; }
    void setPointSize(float px) { pointSize_ = std::max(1.0f, px); emit changed(); }
    bool polygonOffsetEnabled() const { return polygonOffset_; }
    void setPolygonOffsetEnabled(bool enabled) { polygonOffset_ = enabled; emit changed(); }
    int memoryBudgetMB() const { return memoryBudgetMB_; }
    void setMemoryBudgetMB(int mb) { memoryBudgetMB_ = std::max(16, mb); emit changed(); }

private:
    source::Tile3DSource* source_ = nullptr;
    bool anchorSet_ = false;
    double anchorLon_ = 0.0;
    double anchorLat_ = 0.0;
    double anchorHeight_ = 0.0;
    bool useGlobePlacement_ = false;
    int maxScreenSpaceError_ = 16;
    int maxVisibleTiles_ = 512;
    float pointSize_ = 2.0f;
    bool polygonOffset_ = true;
    int memoryBudgetMB_ = 256;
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
    /** 按 id 移除单个模型实例及其资源；返回是否找到并移除。 */
    bool removeInstance(const QString& id)
    {
        for (int i = 0; i < instances_.size(); ++i) {
            if (instances_.at(i).id == id) {
                instances_.removeAt(i);
                if (i < assets_.size()) {
                    assets_.removeAt(i);
                }
                emit changed();
                return true;
            }
        }
        return false;
    }
    const QVector<source::ModelInstance>& instances() const { return instances_; }
    const QVector<std::shared_ptr<source::ModelAsset>>& assets() const { return assets_; }

private:
    QVector<source::ModelInstance> instances_;
    QVector<std::shared_ptr<source::ModelAsset>> assets_;
};

} // namespace layer
} // namespace maplite
