#include "maplite/layer/BaseLayer.h"

#include "maplite/source/Tiles3D/Tile3DSource.h"
#include "maplite/source/VectorTileSource.h"
#include "maplite/style/MapboxStyle.h"

#include <QSet>
#include <algorithm>

namespace maplite {
namespace layer {

BaseLayer::BaseLayer(QObject* parent)
    : QObject(parent)
{
}

void BaseLayer::setId(const QString& id)
{
    if (id_ == id) {
        return;
    }
    id_ = id;
    emit idChanged();
    emit changed();
}

void BaseLayer::setName(const QString& name)
{
    if (name_ == name) {
        return;
    }
    name_ = name;
    emit nameChanged();
    emit changed();
}

void BaseLayer::setVisible(bool visible)
{
    if (visible_ == visible) {
        return;
    }
    visible_ = visible;
    emit visibleChanged(visible_);
    emit changed();
}

void BaseLayer::setOpacity(double opacity)
{
    const double o = std::clamp(opacity, 0.0, 1.0);
    if (std::abs(o - opacity_) < 1e-12) {
        return;
    }
    opacity_ = o;
    emit opacityChanged(opacity_);
    emit changed();
}

void BaseLayer::setZIndex(int zIndex)
{
    if (zIndex_ == zIndex) {
        return;
    }
    zIndex_ = zIndex;
    emit zIndexChanged(zIndex_);
    emit changed();
}

void BaseLayer::setClipGeometry(std::shared_ptr<geom::Geometry> clip)
{
    clipGeometry_ = std::move(clip);
    emit changed();
}

void BaseLayer::setExtentLimit(const Extent& extent)
{
    extentLimit_ = extent;
    emit changed();
}

void BaseLayer::clearExtentLimit()
{
    if (!extentLimit_.isValid()) return;
    extentLimit_ = Extent::empty();
    emit changed();
}

void BaseLayer::setViewportClip(const QRectF& normalizedClip)
{
    const QRectF clamped = normalizedClip.intersected(QRectF(0.0, 0.0, 1.0, 1.0));
    if (clamped == viewportClip_) return;
    viewportClip_ = clamped;
    emit changed();
}

bool BaseLayer::allowsCoordinate(const Coordinate& coordinate) const
{
    if (extentLimit_.isValid() && !extentLimit_.contains(coordinate)) {
        return false;
    }
    if (clipGeometry_) {
        if (const auto* poly = dynamic_cast<const geom::Polygon*>(clipGeometry_.get())) {
            if (!poly->contains(coordinate)) {
                return false;
            }
        }
    }
    return true;
}

bool BaseLayer::allowsExtent(const Extent& extent) const
{
    if (!extent.isValid()) return false;
    if (extentLimit_.isValid() && !extentLimit_.intersects(extent)) {
        return false;
    }
    if (clipGeometry_) {
        if (clipGeometry_->type() == GeometryType::Polygon) {
            return clipGeometry_->intersectsExtent(extent);
        }
    }
    return true;
}

void Tile3DLayer::setSource(source::Tile3DSource* source)
{
    if (source_ == source) {
        return;
    }
    if (source_) {
        disconnect(source_, nullptr, this, nullptr);
    }
    source_ = source;
    if (source_) {
        connect(source_, &source::Tile3DSource::tilesetLoaded, this,
                [this](int) { emit changed(); });
        connect(source_, &source::Tile3DSource::tileContentReady, this,
                [this](const QString&) { emit changed(); });
        connect(source_, &source::Tile3DSource::tileContentFailed, this,
                [this](const QString&, const QString&) { emit changed(); });
        connect(source_, &source::Tile3DSource::tileRetryRequested, this,
                [this]() { emit changed(); });
    }
    emit changed();
}

void Tile3DLayer::setAnchor(double lonDeg, double latDeg, double heightM)
{
    anchorSet_ = true;
    anchorLon_ = lonDeg;
    anchorLat_ = latDeg;
    anchorHeight_ = heightM;
    emit changed();
}

void VectorLayer::setSource(source::VectorSource* source)
{
    if (source_ == source) {
        return;
    }
    if (source_) {
        disconnect(source_, nullptr, this, nullptr);
    }
    source_ = source;
    if (source_) {
        connect(source_, &source::VectorSource::changed, this, [this]() { emit changed(); });
    }
    ++styleRevision_;
    emit changed();
}

void VectorLayer::setStyle(const style::Style& style)
{
    style_ = style;
    ++styleRevision_;
    emit changed();
}

void VectorLayer::setStyles(const style::StyleList& styles)
{
    styles_ = styles;
    ++styleRevision_;
    emit changed();
}

void VectorLayer::setStyleFunction(style::StyleFunction fn)
{
    styleFunction_ = std::move(fn);
    ++styleRevision_;
    emit changed();
}

void VectorLayer::setMultiStyleFunction(style::MultiStyleFunction fn)
{
    multiStyleFunction_ = std::move(fn);
    ++styleRevision_;
    emit changed();
}

style::Style VectorLayer::resolveStyle(const Feature& feature, double resolution) const
{
    if (feature.style()) {
        return *feature.style();
    }
    if (styleFunction_) {
        return styleFunction_(feature, resolution);
    }
    if (!styles_.isEmpty()) {
        return styles_.first();
    }
    return style_;
}

style::StyleList VectorLayer::resolveStyles(const Feature& feature, double resolution) const
{
    if (feature.styles()) {
        return *feature.styles();
    }
    if (feature.style()) {
        return style::StyleList{*feature.style()};
    }
    if (multiStyleFunction_) {
        return multiStyleFunction_(feature, resolution);
    }
    if (styleFunction_) {
        return style::StyleList{styleFunction_(feature, resolution)};
    }
    if (!styles_.isEmpty()) {
        return styles_;
    }
    return style::StyleList{style_};
}

void VectorLayer::setFilter(FeatureFilter filter)
{
    filter_ = std::move(filter);
    ++styleRevision_;
    emit changed();
}

bool VectorLayer::acceptsFeature(const Feature& feature, double resolution) const
{
    return !filter_ || filter_(feature, resolution);
}

void VectorLayer::setCustomHitTest(CustomHitTest fn)
{
    customHitTest_ = std::move(fn);
}

void VectorLayer::setCustomFeatureRenderer(CustomFeatureRenderer fn)
{
    customRenderer_ = std::move(fn);
    ++styleRevision_;
    emit changed();
}

void VectorTileLayer::setSource(source::VectorTileSource* source)
{
    if (source_ == source) {
        return;
    }
    if (source_) {
        disconnect(source_, nullptr, this, nullptr);
    }
    source_ = source;
    if (source_) {
        connect(source_, &source::VectorTileSource::changed, this, [this]() { emit changed(); });
        connect(source_, &source::VectorTileSource::tileReady, this,
                [this](TileCoord) { emit changed(); });
        connect(source_, &source::VectorTileSource::tileFailed, this,
                [this](TileCoord, const QString&) { emit changed(); });
        connect(source_, &source::VectorTileSource::tileRetryRequested, this,
                [this]() { emit changed(); });
    }
    ++styleRevision_;
    emit changed();
}

void VectorTileLayer::setStyle(const style::Style& style)
{
    style_ = style;
    ++styleRevision_;
    emit changed();
}

void VectorTileLayer::setStyles(const style::StyleList& styles)
{
    styles_ = styles;
    ++styleRevision_;
    emit changed();
}

void VectorTileLayer::setStyleFunction(style::StyleFunction fn)
{
    styleFunction_ = std::move(fn);
    ++styleRevision_;
    emit changed();
}

void VectorTileLayer::setMultiStyleFunction(style::MultiStyleFunction fn)
{
    multiStyleFunction_ = std::move(fn);
    ++styleRevision_;
    emit changed();
}

style::Style VectorTileLayer::resolveStyle(const Feature& feature, double resolution) const
{
    if (feature.style()) {
        return *feature.style();
    }
    if (styleFunction_) {
        return styleFunction_(feature, resolution);
    }
    if (!styles_.isEmpty()) {
        return styles_.first();
    }
    return style_;
}

style::StyleList VectorTileLayer::resolveStyles(const Feature& feature, double resolution) const
{
    if (feature.styles()) {
        return *feature.styles();
    }
    if (feature.style()) {
        return style::StyleList{*feature.style()};
    }
    if (multiStyleFunction_) {
        return multiStyleFunction_(feature, resolution);
    }
    if (styleFunction_) {
        return style::StyleList{styleFunction_(feature, resolution)};
    }
    if (!styles_.isEmpty()) {
        return styles_;
    }
    return style::StyleList{style_};
}

void VectorTileLayer::setFilter(FeatureFilter filter)
{
    filter_ = std::move(filter);
    ++styleRevision_;
    emit changed();
}

bool VectorTileLayer::acceptsFeature(const Feature& feature, double resolution) const
{
    return !filter_ || filter_(feature, resolution);
}

void VectorTileLayer::setMapboxStyle(std::shared_ptr<const style::MapboxStyle> mapStyle)
{
    mapboxStyle_ = std::move(mapStyle);
    ++styleRevision_;
    emit changed();
}

bool VectorTileLayer::setMapboxStyleJson(const QByteArray& json, QString* error)
{
    auto parsed = style::MapboxStyle::fromJson(json, error);
    if (!parsed) {
        return false;
    }
    setMapboxStyle(parsed);
    return true;
}

LayerGroup::LayerGroup(QObject* parent)
    : BaseLayer(parent)
{
}

void LayerGroup::addLayer(std::shared_ptr<BaseLayer> layer)
{
    if (!layer || layer.get() == this) {
        return;
    }
    // 若待加入的组已经包含 this，再加入会形成环并导致递归死循环。
    if (auto* group = dynamic_cast<LayerGroup*>(layer.get())) {
        if (group->containsLayer(this)) {
            return;
        }
    }
    connect(layer.get(), &BaseLayer::changed, this, &BaseLayer::changed);
    layers_.push_back(std::move(layer));
    emit changed();
}

bool LayerGroup::containsLayer(const BaseLayer* layer) const
{
    QSet<const BaseLayer*> visited;
    return containsLayerImpl(layer, visited);
}

bool LayerGroup::containsLayerImpl(const BaseLayer* layer, QSet<const BaseLayer*>& visited) const
{
    if (!layer || visited.contains(this)) {
        return false;
    }
    visited.insert(this);
    if (layer == this) {
        return true;
    }
    for (const auto& child : layers_) {
        if (!child) {
            continue;
        }
        if (child.get() == layer) {
            return true;
        }
        if (auto* nested = dynamic_cast<LayerGroup*>(child.get())) {
            if (nested->containsLayerImpl(layer, visited)) {
                return true;
            }
        }
    }
    return false;
}

bool LayerGroup::removeLayer(const QString& id)
{
    for (int i = 0; i < layers_.size(); ++i) {
        if (layers_.at(i) && layers_.at(i)->id() == id) {
            layers_.removeAt(i);
            emit changed();
            return true;
        }
    }
    return false;
}

void LayerGroup::clearLayers()
{
    if (layers_.isEmpty()) {
        return;
    }
    layers_.clear();
    emit changed();
}

std::shared_ptr<BaseLayer> LayerGroup::layerAt(int index) const
{
    if (index < 0 || index >= layers_.size()) {
        return nullptr;
    }
    return layers_.at(index);
}

bool LayerGroup::findDescendant(const BaseLayer* layer, double parentOpacity, bool parentVisible,
                                double& outOpacity, bool& outVisible) const
{
    if (!layer) {
        return false;
    }
    QSet<const BaseLayer*> visited;
    return findDescendantImpl(layer, parentOpacity, parentVisible, outOpacity, outVisible, visited);
}

bool LayerGroup::findDescendantImpl(const BaseLayer* layer, double parentOpacity, bool parentVisible,
                                    double& outOpacity, bool& outVisible,
                                    QSet<const BaseLayer*>& visited) const
{
    if (visited.contains(this)) {
        return false;
    }
    visited.insert(this);
    const double op = parentOpacity * opacity();
    const bool vis = parentVisible && visible();
    if (layer == this) {
        outOpacity = op;
        outVisible = vis;
        return true;
    }
    for (const auto& child : layers_) {
        if (!child) {
            continue;
        }
        if (child.get() == layer) {
            outOpacity = vis && child->visible() ? op * child->opacity() : 0.0;
            outVisible = vis && child->visible();
            return true;
        }
        if (auto* nested = dynamic_cast<LayerGroup*>(child.get())) {
            if (nested->findDescendantImpl(layer, op, vis, outOpacity, outVisible, visited)) {
                return true;
            }
        }
    }
    return false;
}

bool LayerGroup::effectiveVisible(const BaseLayer* layer) const
{
    double opacity = 1.0;
    bool visible = false;
    if (!findDescendant(layer, 1.0, true, opacity, visible)) {
        return false;
    }
    return visible;
}

double LayerGroup::effectiveOpacity(const BaseLayer* layer) const
{
    double opacity = 0.0;
    bool visible = false;
    if (!findDescendant(layer, 1.0, true, opacity, visible)) {
        return 0.0;
    }
    return visible ? opacity : 0.0;
}

} // namespace layer
} // namespace maplite
