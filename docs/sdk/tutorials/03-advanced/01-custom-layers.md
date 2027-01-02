---
title: 高级功能 01：自定义绘制图层深度教程
description: 全面对比并实战 MapLiteQt 的 3 种自定义绘制图层方案：屏幕空间回调、Canvas 动态瓦片与 VectorLayer 自定义要素渲染器
---

# 高级功能 01：自定义绘制图层深度教程

- **阶段**：高级功能
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/layer/BaseLayer.h`、`maplite/render/MapCamera.h`、`maplite/render/VectorStyleRenderer.h`
- **参考实现**：`demo/SdkDemosViewLayer.cpp`（`LAYER-03`）、`demo/SdkDemosDataStyle.cpp`（`STYLE-05`）

---

## 1. 效果截图

![自定义绘制图层渲染效果](../images/custom_layers.png)

> 图中同时叠加了：`addCanvasTileLayer` 交替青蓝半透明网格瓦片、`setTileGridDebugEnabled(true)` 行列号调试线框，以及 `setCustomLayerRenderer` 投影到北京中心坐标的黄色同心圆雷达圈与左上角状态条。

## 2. 三种自定义绘制方案选型对比

| 方案 | API 入口 | 执行阶段与坐标系 | 是否参与图层栈 / 透明度 / `zIndex` | 适用场景 |
| :--- | :--- | :--- | :--- | :--- |
| **A. 屏幕空间叠加回调** | `MapWidget::setCustomLayerRenderer()` | `MapWidget` 叠加层绘制阶段；视口像素（可结合 `MapCamera` 投影） | 否（始终叠加在地图上方） | HUD、雷达扫描圈、水印、全局动态特效 |
| **B. Canvas 动态瓦片图层** | `MapWidget::addCanvasTileLayer()` | `CanvasTileSource` **获取/生成瓦片时**；瓦片像素 `[0..pixelSize)` | **是**（作为标准 `TileLayer` 参与排序、显隐、透明度与裁剪） | 程序化网格、自定义栅格切片、实时算法瓦片 |
| **C. 自定义要素渲染器** | `VectorLayer::setCustomFeatureRenderer()` | 矢量图层绘制阶段；要素几何 + `VectorStyleRenderContext` | **是**（随所属 `VectorLayer` 参与过滤、排序与透明度） | 替代默认 `Style`，按业务规则完全控制每个要素的绘制 |

---

## 2. 方案 A：`setCustomLayerRenderer`（屏幕空间回调）

### 注册回调

```cpp
// 注册回调（同名 id 会覆盖旧回调）
mapWidget->setCustomLayerRenderer(
    QStringLiteral("radar-overlay"),
    [](QPainter& p, const QSize& viewport, const maplite::render::MapCamera& camera) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);

        // 1. 将目标地理坐标（EPSG:3857）投影为屏幕像素
        const maplite::Coordinate target = maplite::proj::fromLonLat(116.3974, 39.9093);
        QPointF screenPt;
        if (maplite::render::VectorStyleRenderer::projectPoint(
                target, camera.origin(), camera.viewProjection(), viewport, &screenPt)) {
            p.setPen(QPen(QColor(0, 188, 212, 220), 2.0));
            p.setBrush(QColor(0, 188, 212, 40));
            p.drawEllipse(screenPt, 36.0, 36.0);
        }

        // 2. 左上角绘制固定信息条
        p.setPen(QColor(255, 255, 255, 230));
        p.setBrush(QColor(20, 30, 46, 175));
        p.drawRoundedRect(QRectF(12, 12, 220, 30), 6, 6);
        p.drawText(QRectF(12, 12, 220, 30), Qt::AlignCenter, QStringLiteral("自定义叠加层"));
        p.restore();
    });
```

### 退出或切换模式时清理（独立执行）

```cpp
mapWidget->removeCustomLayerRenderer(QStringLiteral("radar-overlay"));
```

---

## 3. 方案 B：`addCanvasTileLayer`（动态瓦片图层）

### 添加图层并开启调试网格

```cpp
const QString layerId = mapWidget->addCanvasTileLayer(
    QStringLiteral("custom-canvas-grid"),
    [](const maplite::TileCoord& c, int pixelSize) {
        QImage img(pixelSize, pixelSize, QImage::Format_ARGB32_Premultiplied);
        img.fill(((c.x + c.y) & 1) ? QColor(0, 150, 136, 70)
                                   : QColor(0, 100, 160, 70));
        QPainter p(&img);
        p.setPen(QPen(QColor(255, 255, 255, 160), 1.0));
        p.drawRect(0, 0, pixelSize - 1, pixelSize - 1);
        p.setPen(Qt::white);
        p.drawText(8, 20, QStringLiteral("z=%1 x=%2 y=%3").arg(c.z).arg(c.x).arg(c.y));
        p.end();
        return img;
    },
    /*opacity=*/0.85,
    /*zIndex=*/7);

// 可选：配合瓦片网格调试边框查看行列号
mapWidget->setTileGridDebugEnabled(true);
```

### 退出或移除图层时清理（独立执行）

```cpp
mapWidget->setTileGridDebugEnabled(false);
mapWidget->map()->removeLayer(layerId);
```

> **生命周期说明**：`addCanvasTileLayer` 内部创建的 `CanvasTileSource` 以 `mapWidget` 为父对象（见 `src/qt/MapWidget.cpp`）。调用 `map()->removeLayer(layerId)` 会立即从渲染图层栈移除该图层，但底层 `CanvasTileSource` 对象及其回调闭包默认会随 `mapWidget` 销毁而释放；因此请避免在闭包中捕获体积庞大的临时对象。

---

## 4. 方案 C：`VectorLayer::setCustomFeatureRenderer`

### 接管要素绘制

```cpp
#include "maplite/render/VectorStyleRenderer.h"

auto lyr = std::dynamic_pointer_cast<maplite::layer::VectorLayer>(
    mapWidget->map()->layerById(QStringLiteral("my-vector-layer")));
if (lyr) {
    lyr->setCustomFeatureRenderer(
        [](QPainter& p,
           const maplite::Feature& feature,
           const maplite::render::VectorStyleRenderContext& ctx,
           double opacity) {
            if (!feature.geometry()) {
                return;
            }
            const maplite::Coordinate center = feature.geometry()->extent().center();
            QPointF pt;
            if (maplite::render::VectorStyleRenderer::projectPoint(
                    center, ctx.origin, ctx.mvp, ctx.viewport, &pt)) {
                p.save();
                p.setOpacity(opacity);
                p.setPen(QPen(QColor(0, 188, 212), 2.0));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(pt, 18.0, 18.0);
                p.drawLine(pt + QPointF(-24, 0), pt + QPointF(24, 0));
                p.drawLine(pt + QPointF(0, -24), pt + QPointF(0, 24));
                p.restore();
            }
        });
}
```

### 恢复默认符号样式渲染（独立执行）

```cpp
if (auto lyr = std::dynamic_pointer_cast<maplite::layer::VectorLayer>(
        mapWidget->map()->layerById(QStringLiteral("my-vector-layer")))) {
    lyr->setCustomFeatureRenderer({});
}
```

---

## 5. 性能与线程安全注意事项

1. **禁止在 `paintGL()` 中直接对 `QOpenGLWidget` 创建 `QPainter`**：方案 A / C 在 `MapWidget` 的安全叠加层阶段执行；方案 B 在 `CanvasTileSource` 获取瓦片时绘制离屏 `QImage`，均符合 macOS OpenGL 3.3 Core 规范。
2. **避免在回调中执行磁盘 I/O 或网络请求**：`CanvasTileFunction` 和渲染回调应保持轻量、无阻塞；耗时计算建议先缓存结果。
3. **成对保存/恢复 `QPainter` 状态**：在回调内使用 `p.save()` / `p.restore()`，避免影响后续图层或 HUD 的画笔与透明通道。
4. **退出时显式清理并判空**：调用 `removeCustomLayerRenderer(id)` 或 `lyr->setCustomFeatureRenderer({})`（先确认 `lyr` 非空）以恢复默认渲染状态。

## 6. 验收要点

- 拖拽和缩放地图时，方案 A 的地理坐标投影图形与方案 C 的要素标记均准确跟随地图位置；
- 方案 B 的瓦片图层可在 `LayerListModel` 中控制显隐、透明度与 `zIndex`；
- 分别执行清理代码块后，自定义叠加层、网格图层与接管绘制均正确恢复。
