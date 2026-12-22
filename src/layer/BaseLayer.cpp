#include "maplite/layer/BaseLayer.h"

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

void VectorTileLayer::setSource(source::VectorTileSource* source)
{
    source_ = source;
    emit changed();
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
