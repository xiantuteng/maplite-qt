---
title: RAS-07：山体阴影与海平面淹没模拟
description: 详解 RasterStyle::hillshade 与 RasterStyle::flood 的光照方位/高度角原理、参数调优与真实效果截图
---

# RAS-07：山体阴影与海平面淹没模拟

- **REQ 编号**：`RAS-07`
- **核心头文件**：`maplite/style/RasterStyle.h`
- **效果截图**：

![RasterStyle 山体阴影与淹没模拟效果](../../images/raster_hillshade.png)

## 1. 完整用法示例

```cpp
auto dem = maplite::style::RasterOps::fractal(256, 256, 7, 0.55, 5);
auto elev = maplite::style::RasterOps::scalar(dem, QStringLiteral("mul"), 300.0);

QImage shade = maplite::style::RasterStyle::hillshade(
    elev, /*azimuthDeg=*/315.0, /*altitudeDeg=*/45.0, /*zFactor=*/1.8);
QImage flood = maplite::style::RasterStyle::flood(
    elev, /*waterLevel=*/130.0, QColor(20, 110, 230, 220), /*translucentAbove=*/false);
```

## 2. 参数调优建议

- **`azimuthDeg`（方位角）**：经典西北光照为 `315°`，符合人眼立体视觉习惯。
- **`altitudeDeg`（高度角）**：常用 `35°..55°`；越小阴影越戏剧化、越大地形越平缓。
- **`zFactor`（高程夸张）**：平缓地区可增大到 `2.0..5.0`，山区取 `1.0..1.8`。
- **`waterLevel`（水位）**：高于此值的像元保留地形色带，低于此值的像元着 `waterColor`。
