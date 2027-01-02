---
title: EXP-01：导出 PNG/JPEG/PDF 与按比例尺出图
description: 详解 renderToImage、exportImage、exportPdf 与 exportImageAtScale 的参数与控件叠加条件
---

# EXP-01：导出 PNG/JPEG/PDF 与按比例尺出图

- **REQ 编号**：`EXP-01`
- **核心头文件**：`maplite/qt/MapWidget.h`

- `includeControls=true` 仅在 `logicalSize` 为空或等于当前视口尺寸时生效；
- `exportPdf()` 固定不包含控件（`includeControls=false`）。

```cpp
QImage img = mapWidget->renderToImage(QSize(), 2.0, true);
if (img.isNull()) qWarning() << "导出图像为空";
mapWidget->exportImage(QStringLiteral("map.png"), QSize(1280, 720), 1.0, false);
mapWidget->exportPdf(QStringLiteral("map.pdf"), QSizeF(210.0, 297.0));
mapWidget->exportImageAtScale(QStringLiteral("map_50k.png"), 50000.0, 300.0);
```
