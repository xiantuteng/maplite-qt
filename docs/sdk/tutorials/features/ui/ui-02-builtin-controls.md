---
title: UI-02：内置控件（比例尺/指北针/鼠标位置/版权/图例/鹰眼/全屏）
description: 详解 8 种内置地图控件的添加、停靠位置与真实效果截图
---

# UI-02：内置地图控件

- **REQ 编号**：`UI-02`
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/qt/MapControls.h`
- **效果截图**：

![内置控件与 Overlay 弹窗效果](../../images/controls_overlay.png)

```cpp
mapWidget->addScaleLineControl(maplite::ControlPosition::BottomLeft);
mapWidget->addZoomSliderControl(maplite::ControlPosition::BottomRight);
mapWidget->addRotateControl(maplite::ControlPosition::TopRight);
mapWidget->addMousePositionControl(maplite::ControlPosition::BottomLeft);
mapWidget->addAttributionControl(maplite::ControlPosition::BottomRight);
mapWidget->addLegendControl(maplite::ControlPosition::TopLeft);
mapWidget->addOverviewMapControl(maplite::ControlPosition::TopLeft);
mapWidget->addFullscreenControl(maplite::ControlPosition::TopRight);
```
