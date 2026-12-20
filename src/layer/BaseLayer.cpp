#include "maplite/layer/BaseLayer.h"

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

} // namespace layer
} // namespace maplite
