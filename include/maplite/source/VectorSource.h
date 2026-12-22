#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/core/Extent.h"
#include "maplite/feature/Feature.h"

#include <QObject>
#include <QVector>
#include <functional>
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

    /** 修改指定要素的单个符号样式并通知视图刷新。 */
    bool setFeatureStyle(const QString& id, const style::Style& style);
    /** 修改指定要素的样式列表（多样式叠加，类似 OpenLayers Style[]）。 */
    bool setFeatureStyles(const QString& id, const style::StyleList& styles);
    /** 清除指定要素的自定义样式，恢复使用图层样式。 */
    bool clearFeatureStyle(const QString& id);

    QVector<std::shared_ptr<Feature>> getFeaturesInExtent(const Extent& extent) const;
    Extent extent() const;

    void forEachFeatureInExtent(const Extent& extent,
                                const std::function<void(const std::shared_ptr<Feature>&)>& callback) const;
    std::shared_ptr<Feature> getClosestFeatureToCoordinate(const Coordinate& coordinate) const;

signals:
    void changed();
    void featureAdded(const QString& id);
    void featureRemoved(const QString& id);
    void featureChanged(const QString& id);
    void cleared();

private:
    QVector<std::shared_ptr<Feature>> features_;
};

} // namespace source
} // namespace maplite
