---
title: 高级功能：热力图（HeatmapLayer）
description: 深入讲解 HeatmapLayer 的高斯核密度算法、色带映射、完整用法、radiusPx/blur/maxIntensity/weight 调参策略与真实效果截图
---

# 高级功能：热力图（`HeatmapLayer`）

- **阶段**：高级功能
- **核心头文件**：`maplite/layer/HeatmapLayer.h`
- **源码实现**：`src/render/HeatmapRenderer.cpp`
- **对应示例**：`examples/04_layers_offline/main.cpp`

`HeatmapLayer` 基于点要素空间分布与权重属性，在屏幕空间实时生成连续的密度渐变热力图，适合表达**客流密度、订单热点、告警聚集、污染浓度**等连续场特征。

---

## 1. 效果截图

![热力图 HeatmapLayer 渲染效果](../images/heatmap_layer.png)

> 默认色带从低到高依次为：透明蓝 → 蓝 → 青 → 黄 → 红，重叠区域自动叠加形成高亮热点中心。

---

## 2. 实现原理（对照 `src/render/HeatmapRenderer.cpp`）

`HeatmapRenderer::render()` 在屏幕空间执行 3 步光栅化：

1. **投影与高斯核累加**：
   - 将视口内的每个要素投影到屏幕坐标 `(sx, sy)`（`Point` 取坐标，`MultiPoint` 遍历所有点，其余几何取包围盒中心）。
   - 核半径上限被钳制为 `maxR = min(radiusPx, 128)`。
   - 高斯标准差由模糊度决定：
     $$\sigma = \max(0.5,\; \text{maxR} \times (0.35 + 0.55 \times \text{blur}))$$
   - 在以 `(cx, cy)` 为中心、半径 `maxR` 的圆形窗口内，把 `weight * exp(-d² / (2σ²))` 累加到浮点密度缓冲 `density[y * w + x]`。
2. **强度归一化**：
   - 若 `maxIntensity > 0`，直接使用固定上限 `maxVal = maxIntensity`；
   - 若 `maxIntensity <= 0`（默认），自动扫描当前视口密度缓冲最大值 `maxVal = max(density)`，确保任意缩放级别下都能看到完整色阶。
3. **色带 LUT 映射与透明度衰减**：
   - 计算归一化值 `t = clamp(v / maxVal, 0, 1)`，在 `gradient` 色标间线性插值取色（未设置时使用默认蓝→青→黄→红色带）。
   - 最终像素 Alpha 为 `c.alphaF() * clamp(t * 1.4, 0, 1)`，使低密度边缘自然羽化透明。

---

## 3. 完整用法示例

```cpp
#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/HeatmapLayer.h"
#include "maplite/source/VectorSource.h"

// 1. 准备带权重属性的点数据源
auto* rawPoints = new maplite::source::VectorSource(mapWidget);
for (int i = 0; i < 120; ++i) {
    const int clusterIdx = i % 3;
    const double baseLon = clusterIdx == 0 ? 116.32 : (clusterIdx == 1 ? 116.44 : 116.39);
    const double baseLat = clusterIdx == 0 ? 39.92  : (clusterIdx == 1 ? 39.91  : 39.84);
    const double a = i * 1.1;
    const double d = 0.006 * (i % 15);
    auto f = std::make_shared<maplite::Feature>(
        QStringLiteral("h-%1").arg(i),
        std::make_shared<maplite::geom::Point>(
            maplite::proj::fromLonLat(baseLon + std::cos(a) * d,
                                      baseLat + std::sin(a) * d * 0.8)));
    f->properties().insert(QStringLiteral("weight"), 0.3 + (i % 5) * 0.2);
    rawPoints->addFeature(f);
}

// 2. 创建并配置 HeatmapLayer
auto heat = std::make_shared<maplite::layer::HeatmapLayer>();
heat->setId(QStringLiteral("heatmap-layer"));
heat->setName(QStringLiteral("热点密度图"));
heat->setZIndex(10);
heat->setOpacity(0.85);
heat->setRadiusPx(36);
heat->setBlur(0.6);
heat->setWeightProperty(QStringLiteral("weight"));
heat->setMaxIntensity(0.0); // <=0 自动归一化

// 可选：自定义色带（冷色 -> 暖色）
heat->setGradient({
    {0.0,  QColor(10, 20, 80, 0)},
    {0.3,  QColor(0, 150, 255, 180)},
    {0.6,  QColor(255, 220, 0, 215)},
    {1.0,  QColor(229, 57, 53, 245)},
});

heat->setSource(rawPoints);
mapWidget->map()->addLayer(heat);
```

也可以使用自定义权重函数替代属性名：

```cpp
heat->setWeightFunction([](const maplite::Feature& f) {
    return std::max(0.1, f.property(QStringLiteral("count"), 1.0).toDouble() / 10.0);
});
```

---

## 4. 参数详解与调优指南

| 方法（Getter / Setter） | 类型 | 默认值 | 调大效果 | 调小效果 |
| :--- | :--- | :--- | :--- | :--- |
| `radiusPx()` / `setRadiusPx(px)` | `int` | `30`（上限 `128`） | 热点范围更宽、连成大片，但 CPU 计算量按半径平方增长 | 热点更锐利、独立点更明显、渲染更快 |
| `blur()` / `setBlur(blur)` | `double` | `0.5` | 高斯 $\sigma$ 更大，过渡更柔和顺滑 | 高斯 $\sigma$ 更小，中心更集中、边界更硬朗 |
| `maxIntensity()` / `setMaxIntensity(v)` | `double` | `0.0` | 高亮阈值提高，红色区域减少；**可保持跨视口颜色可比** | `≤0` 自动归一化，任意视口都有红色峰值，但拖动时会随视口动态变色 |
| `weightProperty()` / `setWeightProperty(k)` | `QString` | `"weight"` | 读取指定属性作为权重（缺省时按 `1.0`） | — |
| `weightFunction()` / `setWeightFunction(fn)` | 回调 | 空 | 优先于 `weightProperty`，适合非线性权重（如 `log(count)`） | — |
| `gradient()` / `setGradient(stops)` | `QVector<HeatmapGradientStop>` | 默认蓝→青→黄→红 | 定义自定义色标（`offset ∈ [0,1]`） | — |

### 场景调参建议

- **防止拖动地图时热点颜色闪烁**：不要一直用 `maxIntensity = 0`，先根据业务典型峰值设定一个固定值（例如 `maxIntensity = 8.0`）。
- **大量点导致帧率下降**：把 `radiusPx` 从 `50` 降到 `24..32` 可成倍提升 CPU 密度累加性能（计算量近似 $\propto O(N \cdot R^2)$）。
- **突出叠加底图道路信息**：把图层 `opacity` 设为 `0.65..0.8`，不要设为 `1.0`。

---

## 5. 常见问题与排查

- **为什么某个权重很大的点没有显示？**：`HeatmapRenderer` 会忽略 `weight <= 0` 或非有限坐标的点。
- **为什么 `radiusPx` 设为 `200` 和 `128` 效果一样？**：源码内部对单点核半径做了上限钳制 `maxR = min(radiusPx, 128)` 以防止性能失控。
- **如何与卷帘对比配合？**：直接调用 `mapWidget->setLayerSwipe("heatmap-layer", 0.5, Qt::Vertical)`，可参考截图 [`layer_swipe.png`](../images/layer_swipe.png)。
