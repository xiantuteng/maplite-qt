---
title: RAS-01：整幅配准影像图层（ImageTileSource）
description: 详解 MapWidget::addImageLayer / addImageFileLayer 与 ImageTileSource 的重采样与投影转换原理
---

# RAS-01：整幅配准影像图层（`ImageTileSource`）

- **REQ 编号**：`RAS-01`
- **核心头文件**：`maplite/source/ImageTileSource.h`、`maplite/qt/MapWidget.h`

## 1. 实现原理

`ImageTileSource` 持有一张带地理范围（`extent`）和源投影（`sourceProjection`）的 `QImage`，按 `EPSG:3857` 瓦片网格实时重采样切片并缓存，从而可无缝参与图层栈、透明度、卷帘对比与导出。

## 2. 完整用法示例

```cpp
QString layerId = mapWidget->addImageFileLayer(
    QStringLiteral("overlay.png"),
    maplite::Extent{116.0, 39.5, 117.0, 40.5},
    QStringLiteral("EPSG:4326"),
    /*opacity=*/0.75);
```
