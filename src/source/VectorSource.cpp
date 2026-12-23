#include "maplite/source/VectorSource.h"

#include <limits>

namespace maplite {
namespace source {

VectorSource::VectorSource(QObject* parent)
    : QObject(parent)
{
}

void VectorSource::addFeature(std::shared_ptr<Feature> feature)
{
    if (!feature) {
        return;
    }
    features_.push_back(feature);
    bumpRevision();
    emit featureAdded(feature->id());
    emit changed();
}

void VectorSource::addFeatures(const QVector<std::shared_ptr<Feature>>& features)
{
    for (const auto& f : features) {
        if (!f) {
            continue;
        }
        features_.push_back(f);
        emit featureAdded(f->id());
    }
    if (!features.isEmpty()) {
        bumpRevision();
        emit changed();
    }
}

bool VectorSource::removeFeature(const QString& id)
{
    for (int i = 0; i < features_.size(); ++i) {
        if (features_.at(i) && features_.at(i)->id() == id) {
            features_.removeAt(i);
            bumpRevision();
            emit featureRemoved(id);
            emit changed();
            return true;
        }
    }
    return false;
}

void VectorSource::clear()
{
    if (features_.isEmpty()) {
        return;
    }
    features_.clear();
    bumpRevision();
    emit cleared();
    emit changed();
}

std::shared_ptr<Feature> VectorSource::featureById(const QString& id) const
{
    for (const auto& f : features_) {
        if (f && f->id() == id) {
            return f;
        }
    }
    return nullptr;
}

bool VectorSource::setFeatureStyle(const QString& id, const style::Style& style)
{
    const auto feature = featureById(id);
    if (!feature) {
        return false;
    }
    feature->clearStyles();
    feature->setStyle(style);
    bumpRevision();
    emit featureChanged(id);
    emit changed();
    return true;
}

bool VectorSource::setFeatureStyles(const QString& id, const style::StyleList& styles)
{
    const auto feature = featureById(id);
    if (!feature) {
        return false;
    }
    feature->clearStyle();
    feature->setStyles(styles);
    bumpRevision();
    emit featureChanged(id);
    emit changed();
    return true;
}

void VectorSource::notifyFeatureChanged(const QString& id)
{
    bumpRevision();
    emit featureChanged(id);
    emit changed();
}

bool VectorSource::clearFeatureStyle(const QString& id)
{
    const auto feature = featureById(id);
    if (!feature) {
        return false;
    }
    feature->clearStyle();
    feature->clearStyles();
    bumpRevision();
    emit featureChanged(id);
    emit changed();
    return true;
}

QVector<std::shared_ptr<Feature>> VectorSource::getFeaturesInExtent(const Extent& extent) const
{
    QVector<std::shared_ptr<Feature>> out;
    if (extent.isEmpty()) {
        return out;
    }
    for (const auto& f : features_) {
        if (!f || !f->geometry()) {
            continue;
        }
        if (extent.intersects(f->geometry()->extent())) {
            out.push_back(f);
        }
    }
    return out;
}

Extent VectorSource::extent() const
{
    Extent e = Extent::empty();
    for (const auto& f : features_) {
        if (f && f->geometry()) {
            e.expand(f->geometry()->extent());
        }
    }
    return e;
}

void VectorSource::forEachFeatureInExtent(
    const Extent& extent,
    const std::function<void(const std::shared_ptr<Feature>&)>& callback) const
{
    if (!callback || extent.isEmpty()) {
        return;
    }
    for (const auto& f : features_) {
        if (!f || !f->geometry()) {
            continue;
        }
        if (f->geometry()->intersectsExtent(extent)) {
            callback(f);
        }
    }
}

std::shared_ptr<Feature> VectorSource::getClosestFeatureToCoordinate(const Coordinate& coordinate) const
{
    std::shared_ptr<Feature> best;
    double bestD = std::numeric_limits<double>::infinity();
    for (const auto& f : features_) {
        if (!f || !f->geometry()) {
            continue;
        }
        const Coordinate closest = f->geometry()->closestPoint(coordinate);
        if (!closest.isValid()) {
            continue;
        }
        const double d = coordinate.distance2D(closest);
        if (d < bestD) {
            bestD = d;
            best = f;
        }
    }
    return best;
}

} // namespace source
} // namespace maplite
