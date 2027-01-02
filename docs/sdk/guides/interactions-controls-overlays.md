---
title: 交互、控件与浮层指南
description: 详尽列出全部导航开关、7 种可插拔交互参数与信号、8 种内置控件、Overlay 锚点枚举及 MapSyncGroup 参数
---

# 交互、控件与浮层指南

## 1. `MapWidget` 内置导航开关

| 方法签名（Getter / Setter 配对） | 默认值 | 说明 |
| :--- | :--- | :--- |
| `dragPanEnabled()` / `setDragPanEnabled(bool)` | `true` | 左键拖拽平移地图 |
| `dragRotateEnabled()` / `setDragRotateEnabled(bool)` | `true` | 右键/组合键旋转或倾斜视角 |
| `wheelZoomEnabled()` / `setWheelZoomEnabled(bool)` | `true` | 鼠标滚轮缩放 |
| `doubleClickZoomEnabled()` / `setDoubleClickZoomEnabled(bool)` | `true` | 双击放大 |
| `keyboardPanZoomEnabled()` / `setKeyboardPanZoomEnabled(bool)` | `true` | 方向键平移 / 加减键缩放（等价于 `setKeyboardNavigationEnabled()`） |
| `inertiaEnabled()` / `setInertiaEnabled(bool)` | `true` | 拖拽松手后的惯性滑动 |

---

## 2. 可插拔交互（`maplite/interaction/Interaction.h`）

全部交互继承自 `maplite::Interaction`，支持 `active()` / `setActive(bool)`、`map()` / `setMap(Map*)` 与 `activeChanged(bool)`。

| 交互类 | 构造函数 | 核心参数方法（Getter / Setter 配对）与默认值 | 信号 |
| :--- | :--- | :--- | :--- |
| `SelectInteraction` | `SelectInteraction(parent)` | `tolerancePx()` / `setTolerancePx(double px = 6.0)`、`selectedFeatures()`、`clearSelection()` | `selectionChanged()` |
| `HoverInteraction` | `HoverInteraction(parent)` | `tolerancePx()` / `setTolerancePx(double px = 6.0)`、`hoveredFeatures()`、`clearHover()` | `hoverChanged()`、`featureHovered(id)`、`featureUnhovered(id)` |
| `BoxSelectInteraction` | `BoxSelectInteraction(parent)` | `minDragPx()` / `setMinDragPx(double px = 3.0)`、`boxStyle()` / `setBoxStyle(style)`、`selectedFeatures()` / `setSelectedFeatures(features)`、`clearSelection()`（Ctrl 切换 / Shift 追加） | `selectionChanged()`、`boxChanged()` |
| `DrawInteraction` | `DrawInteraction(target, DrawType, parent)` | `DrawType`: `Point` / `LineString` / `Polygon` / `Circle`；`target()` / `setTarget()`、`sketchStyle()` / `setSketchStyle(style)`、`featureStyles()` / `setFeatureStyle(style)` / `setFeatureStyles(styles)`、`finishDrawing()`、`abortDrawing()` | `drawStart()`、`drawEnd(feature)`、`drawAbort()`、`sketchChanged()` |
| `ModifyInteraction` | `ModifyInteraction(target, parent)` | `source()` / `setSource()`、`tolerancePx()` / `setTolerancePx(6.0)`、`snapSource()` / `setSnapSource(VectorSource*)`、`snapTolerancePx()` / `setSnapTolerancePx(8.0)`（拖拽顶点，支持吸附） | `modifyStart(id)`、`modifyChanged(id)`、`modifyEnd(id)` |
| `TranslateInteraction` | `TranslateInteraction(target, parent)` | `source()` / `setSource()`、`tolerancePx()` / `setTolerancePx(6.0)`（拖拽整体平移要素） | `translateStart(id)`、`translateChanged(id)`、`translateEnd(id)` |
| `MeasureInteraction` | `MeasureInteraction(parent)` | `mode()` / `setMode(MeasureMode::Distance | Area)`、`geodesic()` / `setGeodesic(bool = true)`、`targetSource()` / `setTargetSource(VectorSource*)`、`sketchStyle()` / `setSketchStyle(style)`、`reset()`、`finish()`、`value()`、`unit()`、`resultText()` | `measureStarted()`、`measureChanged()`、`measureFinished(val, unit, text)`、`measureAborted()` |

---

## 3. 内置控件与自定义控件宿主

停靠位置枚举 `maplite::ControlPosition`：`TopLeft`、`TopRight`、`BottomLeft`、`BottomRight`。

| 方法签名 | 默认位置 | 返回控件类型 |
| :--- | :--- | :--- |
| `addScaleLineControl(position)` | `BottomLeft` | `ScaleLineWidget*` |
| `addZoomSliderControl(position, orientation, showButtons)` | `BottomRight`、`Horizontal`、`true` | `ZoomSliderWidget*` |
| `addRotateControl(position)` | `TopRight` | `RotateControlWidget*` |
| `addMousePositionControl(position)` | `BottomLeft` | `MousePositionWidget*` |
| `addAttributionControl(position)` | `BottomRight` | `AttributionWidget*` |
| `addLegendControl(position)` | `TopLeft` | `LegendWidget*` |
| `addOverviewMapControl(position)` | `TopLeft` | `OverviewMapWidget*` |
| `addFullscreenControl(position)` | `TopRight` | `QWidget*` |
| `addControlWidget(widget, position, id)` | `TopLeft`、`""` | `bool`（`MapWidget` 接管所有权） |

辅助方法：`removeControlWidget(widget)`、`controlWidget(id)`、`controlMargin()` / `setControlMargin(int px)`、`toggleFullScreen()`、`isMapFullScreen()`。

底层 `Control` / `ScaleLineControl`（`maplite/control/Control.h`）同样提供配对方法：`id()` / `setId()`、`visible()` / `setVisible()`、`position()` / `setPosition()`、`units()` / `setUnits()`、`maxWidthPx()` / `setMaxWidthPx()`。

---

## 4. `Overlay` 地理坐标浮层

锚点枚举 `maplite::OverlayPositioning`（9 种）：
`BottomLeft`、`BottomCenter`、`BottomRight`、`CenterLeft`、`CenterCenter`、`CenterRight`、`TopLeft`、`TopCenter`、`TopRight`。

底层 `Overlay` 对象（`maplite/core/Overlay.h`）提供配对属性：`id()` / `setId()`、`visible()` / `setVisible()`、`position()` / `setPosition()`、`offset()` / `setOffset()`、`positioning()` / `setPositioning()`。

| 方法签名 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `addOverlayWidget(id, widget, position, positioning, offset)` | `TopLeft`、`(0,0)` | 挂载自定义 `QWidget`（接管所有权） |
| `showOverlayPopup(id, content, position, positioning, offset)` | `BottomCenter`、`(0,-12)` | 挂载弹窗并自动替换同名旧弹窗 |
| `showOverlayTooltip(id, text, position, timeoutMs)` | `timeoutMs = 3000` | 显示气泡提示，超时自动隐藏 |
| `setOverlayPosition(id, position)` | — | 更新锚定地理坐标 |
| `setOverlayOffset(id, offset)` | — | 更新屏幕像素偏移 |
| `setOverlayPositioning(id, positioning)` | — | 更新锚点对齐方式 |
| `removeOverlayWidget(id)` / `hideOverlay(id)` | — | 移除或隐藏浮层 |

---

## 5. 多地图联动（`MapSyncGroup`）

| 方法签名 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `addMap(MapWidget* map)` / `removeMap(MapWidget* map)` / `clear()` | — | 增删联动成员 |
| `syncRotation()` / `setSyncRotation(bool enabled)` | `true` | 是否同步旋转角 |
| `syncPitch()` / `setSyncPitch(bool enabled)` | `true` | 是否同步俯仰角 |
| `syncProjection()` / `setSyncProjection(bool enabled)` | `true` | 是否同步投影代码 |

信号：`memberAdded(MapWidget*)`、`memberRemoved(MapWidget*)`、`synchronized(MapWidget* source)`。
