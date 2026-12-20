#pragma once

#include "maplite/core/Extent.h"
#include "maplite/feature/Feature.h"

#include <QObject>
#include <QVector>
#include <memory>

namespace maplite {
namespace source {

class VectorSource : public QObject {
    Q_OBJECT
public:
    explicit VectorSource(QObject* parent = nullptr);

    void addFeature(std::shared_ptr<Feature> feature);
    void addFeatures(const QVector<std::shared_ptr<Feature>>& features);
    bool removeFeature(const QString& id);
    void clear();

    int count() const { return features_.size(); }
    std::shared_ptr<Feature> featureById(const QString& id) const;
    const QVector<std::shared_ptr<Feature>>& features() const { return features_; }

    QVector<std::shared_ptr<Feature>> getFeaturesInExtent(const Extent& extent) const;
    Extent extent() const;

signals:
    void changed();
    void featureAdded(const QString& id);
    void featureRemoved(const QString& id);
    void cleared();

private:
    QVector<std::shared_ptr<Feature>> features_;
};

} // namespace source
} // namespace maplite
