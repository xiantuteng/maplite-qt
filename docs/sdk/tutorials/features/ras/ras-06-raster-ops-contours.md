---
title: RAS-06：栅格运算、分形噪声与等高线提取
description: 详解 RasterOps 的逐像元运算、仿射重采样、滤镜、FBM 分形生成、Marching Squares 等高线与区域生长
---

# RAS-06：栅格运算、分形噪声与等高线提取

- **REQ 编号**：`RAS-06`
- **核心头文件**：`maplite/style/RasterStyle.h`

## 1. 完整用法示例

```cpp
using maplite::style::RasterOps;

// 1. 生成 FBM 分形 DEM 并按标量放大到 0..300m
auto dem = RasterOps::fractal(256, 256, /*seed=*/7, /*roughness=*/0.55, /*octaves=*/5);
auto elev = RasterOps::scalar(dem, QStringLiteral("mul"), 300.0);

// 2. 提取等高线（Marching Squares）
auto lines = RasterOps::contours(elev, /*interval=*/50.0, /*base=*/0.0);

// 3. 滤镜与区域生长
auto blurred = RasterOps::filter(elev, QStringLiteral("boxblur"), 2.0);
auto mask = RasterOps::regionGrow(elev, /*seedX=*/128, /*seedY=*/128, /*tolerance=*/25.0);
```
