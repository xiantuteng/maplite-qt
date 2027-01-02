---
title: UI-01：控件宿主与四角布局（ControlHost）
description: 详解 addControlWidget、removeControlWidget、controlMargin 与缩放滑块控件布局
---

# UI-01：控件宿主与四角布局（`ControlHost`）

- **REQ 编号**：`UI-01`
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/control/Control.h`

```cpp
auto* btn = new QPushButton(QStringLiteral("复位"));
mapWidget->addControlWidget(btn, maplite::ControlPosition::TopLeft, QStringLiteral("reset"));
mapWidget->setControlMargin(12);
mapWidget->addZoomSliderControl(maplite::ControlPosition::BottomRight, Qt::Horizontal, true);
```
