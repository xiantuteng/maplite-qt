---
title: LAYER-01：多瓦片图层叠加与透明混合
description: 详解 TileLayer 叠加顺序（zIndex）、不透明度混合、zoom 可见区间与 tileLayerConfigs 编译流程
---

# LAYER-01：多瓦片图层叠加与透明混合

- **REQ 编号**：`LAYER-01`
- **核心头文件**：`maplite/layer/BaseLayer.h`、`maplite/core/Map.h`、`maplite/qt/MapWidget.h`

## 1. 功能定位与实现原理

`Map` 维护按 `zIndex` 升序稳定排序的图层栈；`MapWidget::tileLayerConfigs()` 递归遍历 `Map`（包括 `LayerGroup`）并编译出实际透明度（父组透明度 × 子图层透明度）与缩放区间，交由 `MapRenderer` 依次混合绘制。

## 2. 完整用法示例

```cpp
auto* overlaySrc = new maplite::source::XYZTileSource(mapWidget);
overlaySrc->setUrlTemplate(QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png"));

auto overlayLayer = std::make_shared<maplite::layer::TileLayer>();
overlayLayer->setId(QStringLiteral("osm-overlay"));
overlayLayer->setName(QStringLiteral("半透明叠加底图"));
overlayLayer->setTileSource(overlaySrc);
overlayLayer->setOpacity(0.5);
overlayLayer->setZIndex(2);
overlayLayer->setMinZoom(2.0);
overlayLayer->setMaxZoom(18.0);
mapWidget->map()->addLayer(overlayLayer);
```

## 3. 参数调优建议

| 方法（Getter / Setter） | 默认值 | 说明 |
| :--- | :--- | :--- |
| `zIndex()` / `setZIndex(int)` | `0` | 数值越大越靠上 |
| `opacity()` / `setOpacity(double)` | `1.0` | `0.0..1.0`；半透明叠加推荐 `0.4..0.7` |
| `minZoom()` / `maxZoom()` | `0.0` / `22.0` | 控制仅在特定比例尺区间请求并显示瓦片 |
