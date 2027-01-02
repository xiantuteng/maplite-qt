---
title: LAYER-02：图层裁剪、卷帘对比与放大镜
description: 详解 setLayerSwipe、setLayerViewportClip、setLayerClipGeometry、setLayerExtentLimit 与 Magnifier 局部放大镜原理及调优
---

# LAYER-02：图层裁剪、卷帘对比与放大镜

- **REQ 编号**：`LAYER-02`
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/layer/BaseLayer.h`
- **效果截图**：

![热力图图层卷帘对比效果](../../images/layer_swipe.png)

## 1. 实现原理

- **视口裁剪/卷帘**：在 `BaseLayer` 上保存归一化矩形 `viewportClip`（`[0..1]`），渲染阶段按像素矩形裁剪绘制区域；`setLayerSwipe()` 即按 `fraction` 生成左/上归一化矩形。
- **地理裁剪/范围限制**：`setClipGeometry()` 与 `setExtentLimit()` 同时过滤渲染与命中测试（`allowsCoordinate()` / `allowsExtent()`）。
- **放大镜**：独立叠加子控件，按 `magnifierZoom` 倍率局部放大 `magnifierCenter` 周围 `magnifierRadius` 像素区域。

## 2. 完整用法示例

```cpp
// 垂直卷帘：左侧 50% 显示指定图层
mapWidget->setLayerSwipe(QStringLiteral("heat-swipe"), 0.5, Qt::Vertical);

// 视口矩形裁剪 / 地理范围限制 / 多边形裁剪
mapWidget->setLayerViewportClip(QStringLiteral("my-layer"), QRectF(0.1, 0.1, 0.8, 0.8));
mapWidget->setLayerExtentLimit(QStringLiteral("my-layer"), extent3857);
mapWidget->setLayerClipGeometry(QStringLiteral("my-layer"), clipPolygon);

// 局部放大镜
mapWidget->setMagnifierOptions(/*radiusPx=*/95.0, /*zoomFactor=*/2.5);
mapWidget->setMagnifierCenter(QPointF(480, 300));
mapWidget->setMagnifierEnabled(true);

// 清除裁剪
mapWidget->clearLayerClipping(QStringLiteral("heat-swipe"));
```

## 3. 参数详解与调优指南

| 方法 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `setLayerSwipe(id, fraction, orientation)` | `Qt::Vertical` | `fraction ∈ [0, 1]`；`Vertical` 左显示、`Horizontal` 上显示 |
| `setMagnifierOptions(radiusPx, zoomFactor)` | `90.0` / `2.5` | 半径越大视野越宽；倍率常用 `2.0..4.0` |
| `magnifierCenter()` / `setMagnifierCenter(pt)` | `(0, 0)` | 可绑定 `mouseMoveEvent` 跟随光标 |
