---
title: 高级功能：风场 / 矢量场（WindFieldLayer）
description: 深入讲解 WindFieldLayer 的双线性采样、欧拉流线积分与箭头渲染原理、完整用法、density/lineLengthPx/arrowSizePx/speedRange 调参指南与真实效果截图
---

# 高级功能：风场 / 矢量场（`WindFieldLayer`）

- **阶段**：高级功能
- **核心头文件**：`maplite/layer/WindFieldLayer.h`
- **源码实现**：`src/render/WindFieldRenderer.cpp`

`WindFieldLayer` 用于可视化规则网格上的二维矢量场（气象风场、洋流、地表水流、电磁场等），支持同时或单独绘制**流线**与**方向箭头**，并按风速大小着色与动态波动。

---

## 1. 效果截图

![风场 WindFieldLayer 渲染效果](../images/wind_field_layer.png)

> 图中为一个合成的涡旋 `(u, v)` 风场：颜色按风速从蓝绿过渡到黄红，同时显示 6 步流线与方向箭头。

---

## 2. 实现原理（对照 `src/render/WindFieldRenderer.cpp`）

1. **规则网格与坐标转换**：
   - 输入 `width × height` 的两个一维 `QVector<float>`：`u`（东向分量）和 `v`（北向分量），数组长度必须严格等于 `width * height`。
   - 渲染时先求视口范围与 `fieldExtent` 的交集 `drawExt`，若 `layer.projection() != view.projectionCode()` 会自动调用 `proj::transformExtent` 与 `proj::transform`。
2. **均匀种子网格与双线性采样**：
   - 在 `drawExt` 上生成 `N × N`（`N = density()`）个均匀种子点。
   - 对每个种子调用 `layer.sampleWind(seed, &u, &v)` 双线性插值获取风矢量，风速 `speed = hypot(u, v)`。
3. **流线积分（Forward Euler）**：
   - 当 `showStreamlines()` 为真时，从种子点出发沿单位方向 `(su/sp, sv/sp)` 向前积分 **6 步**；
   - 步长为 `worldStep = resolution * max(4.0, lineLengthPx / 8.0)`；
   - 叠加轻量相位扰动 `wobble = 1.0 + 0.15 * sin(phase + ix*0.7 + iy*0.5 + step)` 实现动态微摆效果。
4. **箭头绘制与风速配色**：
   - 当 `showArrows()` 为真时，在种子点绘制方向线段与三角箭头；
   - 风速按 `[minSpeed, maxSpeed]` 归一化到 `[0, 1]`，经 `colorStops`（为空时使用默认蓝→绿→黄红渐变）映射颜色。

---

## 3. 完整用法示例

```cpp
#include "maplite/core/Projection.h"
#include "maplite/layer/WindFieldLayer.h"

// 1. 构造 24x24 合成涡旋风场 (u=东向, v=北向)
const int gw = 24, gh = 24;
QVector<float> u(gw * gh), v(gw * gh);
for (int y = 0; y < gh; ++y) {
    for (int x = 0; x < gw; ++x) {
        const double nx = (x - gw * 0.5) / (gw * 0.5);
        const double ny = (y - gh * 0.5) / (gh * 0.5);
        u[y * gw + x] = static_cast<float>(-ny * 8.0 + 2.0);
        v[y * gw + x] = static_cast<float>(nx * 8.0);
    }
}

const auto sw = maplite::proj::fromLonLat(116.10, 39.70);
const auto ne = maplite::proj::fromLonLat(116.70, 40.10);

// 2. 创建并配置 WindFieldLayer
auto wind = std::make_shared<maplite::layer::WindFieldLayer>();
wind->setId(QStringLiteral("wind-layer"));
wind->setName(QStringLiteral("区域风场"));
wind->setZIndex(10);
wind->setField(gw, gh, u, v,
               maplite::Extent(sw.x, sw.y, ne.x, ne.y),
               QStringLiteral("EPSG:3857"));
wind->setDensity(16);
wind->setLineLengthPx(48.0);
wind->setArrowSizePx(8.0);
wind->setSpeedRange(0.0, 10.0);
wind->setShowStreamlines(true);
wind->setShowArrows(true);
mapWidget->map()->addLayer(wind);

// 3. 定时推进相位动画（可选）
auto* timer = new QTimer(mapWidget);
QObject::connect(timer, &QTimer::timeout, mapWidget, [wind]() {
    wind->advanceAnimation(0.08 * wind->animationSpeed());
});
timer->start(50);
```

---

## 4. 参数详解与调优指南

| 方法（Getter / Setter） | 类型 | 默认值 | 调大效果 | 调小效果 |
| :--- | :--- | :--- | :--- | :--- |
| `density()` / `setDensity(n)` | `int` | `18` | 种子网格更密（$N^2$），细节丰富但渲染变慢 | 画面更清爽、箭头不拥挤、性能更高 |
| `lineLengthPx()` / `setLineLengthPx(px)` | `double` | `42.0` | 每步积分步长更长，流线轨迹更长 | 流线短促精炼 |
| `arrowSizePx()` / `setArrowSizePx(px)` | `double` | `8.0` | 箭头更大、远看更清晰 | 箭头小巧，适合高密度网格 |
| `minSpeed()` / `maxSpeed()` / `setSpeedRange(min, max)` | `double` | `0.0` / `10.0` | 色阶覆盖更大风速（如台风 `0..40 m/s`） | 低风速区颜色对比更强烈 |
| `colorStops()` / `setColorStops(stops)` | 渐变色标 | 内置默认色带 | 自定义风速色阶（如气象局标准色表） | — |
| `showStreamlines()` / `setShowStreamlines(bool)` | `bool` | `true` | 显示 6 步积分流线 | 仅显示方向箭头，清爽利落 |
| `showArrows()` / `setShowArrows(bool)` | `bool` | `true` | 显示风向箭头 | 仅显示流线 |
| `animationPhase()` / `setAnimationPhase(p)` | `double` | `0.0` | 直接控制流线相位 | — |
| `animationSpeed()` / `setAnimationSpeed(s)` | `double` | `1.0` | 记录自定义动画倍率供定时器乘算 | — |

### 场景调参建议

- **大风/台风监测**：`setSpeedRange(0.0, 35.0)`，`density = 14..18`，关闭或调细流线突出箭头方向。
- **精细微风/室内外气流**：`setSpeedRange(0.0, 5.0)`，`lineLengthPx = 56..72`，开启流线突出涡旋走向。
- **单点风速查询**：直接调用 `wind->sampleWind(coord, &u, &v)` 获取双线性插值结果，无需自己写插值代码。

---

## 5. 常见问题与排查

- **图层完全不显示**：检查 `wind->hasField()` 是否为 `true`（`u.size() == width * height` 且 `v.size() == width * height`），以及 `fieldExtent` 是否与当前视口相交。
- **不同投影的风场偏移**：确认 `setField()` 最后一个参数 `projection` 与 `extent` 实际坐标系一致（例如经纬度范围必须传 `"EPSG:4326"`）。
