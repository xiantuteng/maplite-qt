---
title: 基础功能 06：内置控件、Overlay 浮层与多图联动
description: 掌握 8 种内置控件、自定义控件宿主、Overlay 弹窗气泡与 MapSyncGroup 双图/多图同步联动
---

# 基础功能 06：内置控件、Overlay 浮层与多图联动

- **阶段**：基础功能
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/qt/MapControls.h`、`maplite/core/Overlay.h`、`maplite/qt/MapSyncGroup.h`
- **对应示例**：`examples/06_controls_export/main.cpp`

---

## 1. 添加内置控件与自定义控件

```cpp
mapWidget->addScaleLineControl(maplite::ControlPosition::BottomLeft);
mapWidget->addZoomSliderControl(maplite::ControlPosition::BottomRight, Qt::Horizontal, true);
mapWidget->addRotateControl(maplite::ControlPosition::TopRight);
mapWidget->addMousePositionControl(maplite::ControlPosition::BottomLeft);
mapWidget->addAttributionControl(maplite::ControlPosition::BottomRight);
mapWidget->addLegendControl(maplite::ControlPosition::TopLeft);
mapWidget->addOverviewMapControl(maplite::ControlPosition::TopLeft);
mapWidget->addFullscreenControl(maplite::ControlPosition::TopRight);

// 挂载任意自定义 QWidget（MapWidget 接管所有权）
auto* resetBtn = new QPushButton(QStringLiteral("复位视图"));
mapWidget->addControlWidget(resetBtn, maplite::ControlPosition::TopLeft, QStringLiteral("reset-btn"));
mapWidget->setControlMargin(12);
```

## 2. 挂载 `Overlay` 地理坐标浮层

![内置控件与 Overlay 弹窗效果](../images/controls_overlay.png)

```cpp
// 便捷弹窗（自动替换同名旧弹窗）
auto* popup = new QLabel(QStringLiteral("<b>天安门</b><br/>116.3974, 39.9093"));
mapWidget->showOverlayPopup(
    QStringLiteral("tiananmen"),
    popup,
    maplite::proj::fromLonLat(116.3974, 39.9093),
    maplite::OverlayPositioning::BottomCenter,
    QPointF(0, -12));

// 悬停气泡（3 秒自动隐藏）
mapWidget->showOverlayTooltip(
    QStringLiteral("tip-1"),
    QStringLiteral("重点监测区域"),
    maplite::proj::fromLonLat(116.41, 39.91),
    3000);

// 动态更新位置或移除
mapWidget->setOverlayPosition(QStringLiteral("tiananmen"), newCoord);
mapWidget->removeOverlayWidget(QStringLiteral("tiananmen"));
```

## 3. 多地图同步联动（`MapSyncGroup`）

```cpp
#include "maplite/qt/MapSyncGroup.h"

auto* syncGroup = new maplite::qt::MapSyncGroup(&window);
syncGroup->addMap(leftMap);
syncGroup->addMap(rightMap);
syncGroup->setSyncRotation(true);
syncGroup->setSyncPitch(true);
syncGroup->setSyncProjection(true);
```

内部自带防反馈循环保护，任意成员控件销毁时自动从组中移除。

## 4. 验收要点

- 四角控件在窗口缩放时自动重排且不重叠；
- 拖动左侧或右侧任意地图，另一侧中心/缩放/旋转/俯仰/投影实时同步。
