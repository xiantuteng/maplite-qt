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
    /** 数据/样式变更版本号（用于瓦片纹理叠加缓存失效）。 */
    quint64 revision() const { return revision_; }
    std::shared_ptr<Feature> featureById(const QString& id) const;
    const QVector<std::shared_ptr<Feature>>& features() const { return features_; }

    /** 修改指定要素的单个符号样式并通知视图刷新。 */
    bool setFeatureStyle(const QString& id, const style::Style& style);
    /** 修改指定要素的样式列表（多样式叠加，类似 OpenLayers Style[]）。 */
    bool setFeatureStyles(const QString& id, const style::StyleList& styles);
    /** 清除指定要素的自定义样式，恢复使用图层样式。 */
    bool clearFeatureStyle(const QString& id);
    /** 要素几何/属性被外部修改后通知视图刷新（编辑交互使用）。 */
    void notifyFeatureChanged(const QString& id);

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
    void bumpRevision() { ++revision_; }

    QVector<std::shared_ptr<Feature>> features_;
    quint64 revision_ = 0;
};

} // namespace source
} // namespace maplite
