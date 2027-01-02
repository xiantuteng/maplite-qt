---
title: UI-03：Overlay 地理坐标浮层、弹窗与气泡提示
description: 详解 addOverlayWidget、showOverlayPopup 与 showOverlayTooltip 的 9 种锚点对齐方式
---

# UI-03：Overlay 地理坐标浮层、弹窗与气泡提示

- **REQ 编号**：`UI-03`
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/core/Overlay.h`
- **效果截图**：

![内置控件与 Overlay 弹窗效果](../../images/controls_overlay.png)

```cpp
auto* popup = new QLabel(QStringLiteral("<b>北京天安门</b><br/>116.3974, 39.9093"));
mapWidget->showOverlayPopup(QStringLiteral("pop"), popup,
                            maplite::proj::fromLonLat(116.3974, 39.9093),
                            maplite::OverlayPositioning::BottomCenter, QPointF(0, -12));
mapWidget->showOverlayTooltip(QStringLiteral("tip"), QStringLiteral("重点区域"),
                              maplite::proj::fromLonLat(116.41, 39.91), 3000);
```
