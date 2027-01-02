---
title: VIEW-04：自定义瓦片网格与 HiDPI 显示倍率
description: 详解 TileGrid 金字塔定义（如 512px 瓦片）、effectivePixelRatio 计算、@2x 瓦片与屏幕空间清晰标签
---

# VIEW-04：自定义瓦片网格与 HiDPI 显示倍率

- **REQ 编号**：`VIEW-04`
- **核心头文件**：`maplite/core/TileGrid.h`、`maplite/qt/MapWidget.h`
- **源码实现**：`src/core/TileGrid.cpp`、`src/qt/MapWidget.cpp`

## 1. 功能定位与适用场景

部分现代地图服务提供 `512px` 高清瓦片或自定义分辨率序列；同时在 Retina/4K 屏上需要按实际像素比提升矢量瓦片光栅化分辨率与注记清晰度。

## 2. 实现原理

- `TileGrid` 定义原点 `origin`、范围 `extent`、层级分辨率数组 `resolutions` 与瓦片尺寸 `tileSize`。
- `effectivePixelRatio() = clamp(devicePixelRatio × userDisplayScale, 1.0, 4.0)`，驱动矢量/占位瓦片尺寸（256px → 512/768/1024px）以及纹理预算 `max(64, 256 / r²)`。
- 开启 `screenSpaceLabelsEnabled` 后，MVT 文字从位图剥离改由屏幕空间 `QPainter` 绘制。

## 3. 完整用法示例

```cpp
// 自定义 512px 瓦片网格
maplite::TileGrid grid512 = maplite::TileGrid::createXYZ(
    maplite::Extent::world3857(), /*maxZoom=*/18, /*tileSize=*/512);
mapWidget->baseMapSource()->setTileGrid(grid512);

// HiDPI 显示倍率与清晰文字
mapWidget->setDisplayScaleMode(maplite::qt::MapWidget::DisplayScaleMode::Auto);
mapWidget->setScreenSpaceLabelsEnabled(true);
qDebug() << "实际内容像素比:" << mapWidget->effectivePixelRatio();
```

## 4. 参数详解与调优指南

| 方法（Getter / Setter） | 默认值 | 调优建议 |
| :--- | :--- | :--- |
| `tileGrid()` / `setTileGrid(grid)` | 默认 256px | 匹配服务端真实切片规格 |
| `displayScaleMode()` / `setDisplayScaleMode(mode)` | `Auto` | 可选 `Percent100` / `Percent125` / `Percent150` / `Percent200` |
| `displayScalePercent()` / `setDisplayScalePercent(p)` | `0`（自动） | 百分比快捷方式 |
| `screenSpaceLabelsEnabled()` / `setScreenSpaceLabelsEnabled(bool)` | `true` | 高分屏强烈建议保持开启 |

## 5. 常见问题与排查

- **切换显示倍率后底图注记大小没变**：只有支持 `@2x` 的源（如 CARTO Voyager）和矢量瓦片会随倍率重光栅化。
