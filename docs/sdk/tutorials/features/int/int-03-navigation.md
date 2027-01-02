---
title: INT-03：导航手势开关与锚点缩放
description: 详解 dragPan/dragRotate/wheelZoom/doubleClickZoom/keyboardPanZoom/inertia 与 zoomAroundPixel
---

# INT-03：导航手势开关与锚点缩放

- **REQ 编号**：`INT-03`
- **核心头文件**：`maplite/qt/MapWidget.h`

```cpp
const bool canPan = mapWidget->dragPanEnabled();
Q_UNUSED(canPan);
mapWidget->setDragPanEnabled(true);
mapWidget->setDragRotateEnabled(true);
mapWidget->setWheelZoomEnabled(true);
mapWidget->setDoubleClickZoomEnabled(true);
mapWidget->setKeyboardPanZoomEnabled(true);
mapWidget->setInertiaEnabled(true);
mapWidget->zoomAroundPixel(QPointF(400, 300), mapWidget->zoom() + 1.0);
```
