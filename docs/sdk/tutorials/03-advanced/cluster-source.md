---
title: 高级功能：点聚合（ClusterSource）
description: 深入讲解 ClusterSource 的两阶段贪心聚合原理、加权质心、完整用法、distancePx/minDistancePx 调参策略与真实效果截图
---

# 高级功能：点聚合（`ClusterSource`）

- **阶段**：高级功能
- **核心头文件**：`maplite/source/ClusterSource.h`、`maplite/layer/BaseLayer.h`
- **源码实现**：`src/source/ClusterSource.cpp`
- **对应示例**：`examples/04_layers_offline/main.cpp`

当视口内存在大量点要素（如门店、监测站、车辆、告警事件）时，直接全部绘制会导致图标重叠、文字遮挡且交互困难。`ClusterSource` 继承自 `VectorSource`，能够按**当前地图分辨率**自动将相邻点聚合为带数量标识的聚合要素。

---

## 1. 效果截图

![点聚合 ClusterSource 渲染效果](../images/cluster_source.png)

> 橙色大圆表示多成员聚合点（居中显示成员数量），蓝色小圆表示未聚合的单点要素。放大地图后聚合点会自动拆分，缩小后自动合并。

---

## 2. 实现原理（对照 `src/source/ClusterSource.cpp`）

`ClusterSource` 的核心流程是 `rebuild()` 函数执行的**两阶段贪心聚簇**：

1. **像素距离换算为地图距离**：
   - `clusterDist = distancePx * lastResolution`
   - `minDist = minDistancePx * lastResolution`
   - 因为距离与 `resolution`（地图单位/像素）成正比，所以在**不同缩放级别下始终保持稳定的屏幕像素聚合半径**。
2. **第一阶段（种子贪心聚类）**：
   - 仅对 `GeometryType::Point` 参与聚合；线/面等非点几何原样透传。
   - 遍历未归组的点作为种子 `origin`，把后续所有满足 `origin.distance2D(p) <= clusterDist` 的点并入同一组。
   - 若组内仅 1 个点，直接保留原要素；若 `≥ 2` 个点，生成一个新 `Feature`：
     - 坐标取成员的**几何质心** `(Σx / n, Σy / n)`；
     - `properties["features"]` = 成员数量 `n`；
     - `properties["featureIds"]` = 成员原始 ID 列表（`QStringList`）；
     - 要素 ID 格式：`cluster-<id1>-<id2>-...`。
3. **第二阶段（最小间距压紧，仅当 `minDistancePx > 0`）**：
   - 对第一阶段产出的结果再次检查，把间距小于 `minDist` 的簇或点进一步合并，并按成员数量加权计算新质心，避免聚合圆圈彼此紧贴或重叠。
4. **视图联动**：
   - 调用 `attachToView(view)` 后，自动监听 `View::viewChanged` 信号，每次缩放/分辨率变化触发 `updateForResolution(view->resolution())` 并发出 `clustersChanged()`。
   - 原始源 `VectorSource` 发生 `changed` 或 `destroyed` 时，也会自动重建或清空。

---

## 3. 完整用法示例

```cpp
#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/source/ClusterSource.h"
#include "maplite/source/VectorSource.h"

// 1. 准备原始点数据源
auto* rawPoints = new maplite::source::VectorSource(mapWidget);
for (int i = 0; i < 80; ++i) {
    const double angle = i * 0.42;
    const double r = 0.015 + (i % 8) * 0.022;
    const double lon = 116.40 + std::cos(angle) * r;
    const double lat = 39.90 + std::sin(angle) * r * 0.78;
    rawPoints->addFeature(std::make_shared<maplite::Feature>(
        QStringLiteral("p-%1").arg(i),
        std::make_shared<maplite::geom::Point>(maplite::proj::fromLonLat(lon, lat))));
}

// 2. 创建 ClusterSource 并绑定视图
auto* cluster = new maplite::source::ClusterSource(mapWidget);
cluster->setSource(rawPoints);
cluster->setDistancePx(48.0);
cluster->setMinDistancePx(16.0);
cluster->attachToView(mapWidget->map()->view());

// 3. 绑定到普通 VectorLayer，按成员数量动态渲染样式
auto clusterLayer = std::make_shared<maplite::layer::VectorLayer>();
clusterLayer->setId(QStringLiteral("cluster-layer"));
clusterLayer->setZIndex(10);
clusterLayer->setSource(cluster);
clusterLayer->setStyleFunction([](const maplite::Feature& f, double) {
    const int count = f.property(QStringLiteral("features"), 1).toInt();
    maplite::style::Style s;
    s.fill.reset();
    s.stroke.reset();

    maplite::style::CircleStyle c;
    c.radius = count > 1 ? static_cast<float>(12.0 + std::min(count, 18)) : 7.0f;
    c.fill = maplite::style::Fill{count > 1 ? QColor(255, 87, 34, 230)
                                            : QColor(33, 150, 243, 230)};
    c.stroke = maplite::style::Stroke{Qt::white, 2.5f};
    s.circle = c;

    if (count > 1) {
        maplite::style::TextStyle t;
        t.text = QString::number(count);
        t.fontSize = 12.0f;
        t.bold = true;
        t.fill = maplite::style::Fill{Qt::white};
        s.text = t;
    }
    return s;
});
mapWidget->map()->addLayer(clusterLayer);

// 4. 点击聚合点时获取全部成员原始要素
QObject::connect(mapWidget, &maplite::qt::MapWidget::featureClicked,
                 mapWidget, [cluster](const QString& id) {
                     auto members = cluster->memberFeatures(id);
                     qDebug() << "命中要素" << id << "包含原始点数量:" << members.size();
                 });
```

---

## 4. 参数详解与调优指南

| 方法（Getter / Setter） | 类型 | 默认值 | 调大效果 | 调小效果 |
| :--- | :--- | :--- | :--- | :--- |
| `distancePx()` / `setDistancePx(px)` | `double` | `20.0` | 聚合更激进，地图更简洁，聚合数字更大 | 聚合更细致，更多独立点可见 |
| `minDistancePx()` / `setMinDistancePx(px)` | `double` | `0.0` | 强制拉开相邻聚合圆圈的最小间距，杜绝重叠 | 允许聚合圆圈紧挨显示（`0` 表示关闭二阶段合并） |
| `source()` / `setSource(src)` | `VectorSource*` | `nullptr` | 输入原始要素源（外部销毁后自动置空） | — |
| `attachedView()` / `attachToView(view)` | `View*` | `nullptr` | 随视图分辨率变化自动重算 | — |
| `lastResolution()` / `updateForResolution(res)` | `double` | `1.0` | 仅在无 `View` 绑定或离屏测试时手动指定分辨率 | — |

### 场景调参建议

- **全国/全省级宏观总览**：`distancePx = 45..60`，`minDistancePx = 20..28`，防止城市中心多个大圆叠加。
- **城市级点位分布**：`distancePx = 28..40`，`minDistancePx = 12..18`，兼顾可读性与区域细节。
- **街区级精细排查**：通过 `VectorLayer::setMaxZoom()` 控制仅在较低缩放层级启用聚合，高缩放层级切换回原始 `VectorSource`。

---

## 5. 常见问题与排查

- **缩放时聚合数量不变化**：确认是否调用了 `cluster->attachToView(mapWidget->map()->view())`。
- **线或面要素没有被聚合**：符合设计，只有 `GeometryType::Point` 参与聚合，其余几何类型直接透传。
- **聚合圆圈互相遮挡**：增大 `minDistancePx`（通常设为最大聚合圆直径的一半左右，如 `18..28`）。
- **如何判断点击的是聚合点还是单点**：使用静态方法 `ClusterSource::isClusterFeature(feature)`。
