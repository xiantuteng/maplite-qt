#include "maplite/source/VectorSource.h"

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
        emit changed();
    }
}

bool VectorSource::removeFeature(const QString& id)
{
    for (int i = 0; i < features_.size(); ++i) {
        if (features_.at(i) && features_.at(i)->id() == id) {
            features_.removeAt(i);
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

} // namespace source
} // namespace maplite
