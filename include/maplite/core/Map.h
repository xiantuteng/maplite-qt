#pragma once

#include "maplite/control/Control.h"
#include "maplite/core/Overlay.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"

#include <QObject>
#include <QPointF>
#include <QVector>
#include <functional>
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
    /** 按 id 查找图层，会递归进入 LayerGroup。 */
    std::shared_ptr<layer::BaseLayer> layerById(const QString& id) const;
    QVector<std::shared_ptr<layer::BaseLayer>> layers() const { return layers_; }

    /** Layers sorted by ascending zIndex (stable). */
    QVector<std::shared_ptr<layer::BaseLayer>> layersByZIndex() const;

    std::shared_ptr<layer::TerrainLayer> terrainLayer() const;
    std::shared_ptr<layer::Model3DLayer> model3DLayer() const;

    void setViewportSize(int widthPx, int heightPx);
    int viewportWidth() const { return viewportWidth_; }
    int viewportHeight() const { return viewportHeight_; }

    void addOverlay(std::shared_ptr<Overlay> overlay);
    bool removeOverlay(const QString& id);
    void clearOverlays();
    QVector<std::shared_ptr<Overlay>> overlays() const { return overlays_; }
    std::shared_ptr<Overlay> overlayById(const QString& id) const;

    void addInteraction(std::shared_ptr<Interaction> interaction);
    bool removeInteraction(Interaction* interaction);
    void clearInteractions();
    QVector<std::shared_ptr<Interaction>> interactions() const { return interactions_; }

    void addControl(std::shared_ptr<Control> control);
    bool removeControl(const QString& id);
    void clearControls();
    QVector<std::shared_ptr<Control>> controls() const { return controls_; }
    std::shared_ptr<Control> controlById(const QString& id) const;

    Coordinate getCoordinateFromPixel(const QPointF& pixel) const;
    QPointF getPixelFromCoordinate(const Coordinate& coordinate) const;

    /**
     * 可选的像素→坐标解析器（例如倾斜地形视图下按地形表面求交）。
     * 返回 true 且坐标为有效值时优先于默认平面映射。
     */
    using PixelCoordinateResolver = std::function<bool(const QPointF&, Coordinate*)>;
    void setPixelCoordinateResolver(PixelCoordinateResolver resolver)
    {
        pixelCoordinateResolver_ = std::move(resolver);
    }
    void clearPixelCoordinateResolver() { pixelCoordinateResolver_ = nullptr; }

    QVector<std::shared_ptr<Feature>> getFeaturesAtPixel(const QPointF& pixel,
                                                         double tolerancePx = 6.0) const;
    bool hasFeatureAtPixel(const QPointF& pixel, double tolerancePx = 6.0) const;

signals:
    void layerAdded(const QString& id);
    void layerRemoved(const QString& id);
    void layersChanged();
    void overlayAdded(const QString& id);
    void overlayRemoved(const QString& id);
    void overlaysChanged();
    void interactionsChanged();
    void controlsChanged();
    void renderRequest();

private:
    void sortLayers();
    void connectLayer(layer::BaseLayer* layer);
    void collectVectorLayers(const std::shared_ptr<layer::BaseLayer>& layer,
                             QVector<layer::VectorLayer*>& out) const;

    View* view_ = nullptr;
    QVector<std::shared_ptr<layer::BaseLayer>> layers_;
    QVector<std::shared_ptr<Overlay>> overlays_;
    QVector<std::shared_ptr<Interaction>> interactions_;
    QVector<std::shared_ptr<Control>> controls_;
    int viewportWidth_ = 1;
    int viewportHeight_ = 1;
    PixelCoordinateResolver pixelCoordinateResolver_;
};

} // namespace maplite
