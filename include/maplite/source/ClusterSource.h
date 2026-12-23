#pragma once

#include "maplite/source/VectorSource.h"

#include <QPointer>

namespace maplite {
class View;
namespace source {

/**
 * 点聚合数据源：按地图分辨率从输入 VectorSource 重建聚合要素。
 * 聚合要素属性：
 *   properties["features"] = 成员数量
 *   properties["featureIds"] = 成员 id 列表
 * 二次聚合时质心按成员数量加权。
 */
class ClusterSource : public VectorSource {
    Q_OBJECT
public:
    explicit ClusterSource(QObject* parent = nullptr);

    /** 设置输入矢量数据源；外部对象销毁后内部 QPointer 会自动置空。 */
    void setSource(VectorSource* source);
    /** 返回当前输入矢量数据源；未设置或已销毁时返回 nullptr。 */
    VectorSource* source() const { return source_; }

    /** 获取聚合像素距离阈值。 */
    double distancePx() const { return distancePx_; }
    /** 设置聚合像素距离阈值（负数将被钳制为 0）。 */
    void setDistancePx(double px);

    /** 获取最小聚合像素间距。 */
    double minDistancePx() const { return minDistancePx_; }
    /** 设置最小聚合像素间距（负数将被钳制为 0）。 */
    void setMinDistancePx(double px);

    /** 按指定地图分辨率（地图单位/像素）重新计算聚合结果。 */
    void updateForResolution(double resolution);

    /** 返回最近一次聚合所使用的分辨率。 */
    double lastResolution() const { return lastResolution_; }

    /** 与 View 联动：视图缩放/分辨率变化时自动重算聚合（REQ-DATA-04）。 */
    void attachToView(View* view);
    View* attachedView() const;

    /** 聚合要素是否为多成员聚合。 */
    static bool isClusterFeature(const Feature& feature);
    /** 返回聚合要素的成员原始要素（按 featureIds 查找，找不到的忽略）。 */
    QVector<std::shared_ptr<Feature>> memberFeatures(const QString& clusterId) const;

signals:
    /** 聚合结果重建完成后发出。 */
    void clustersChanged();

private:
    void rebuild();

    QPointer<VectorSource> source_;
    QPointer<View> view_;
    double distancePx_ = 20.0;
    double minDistancePx_ = 0.0;
    double lastResolution_ = 1.0;
};

} // namespace source
} // namespace maplite
