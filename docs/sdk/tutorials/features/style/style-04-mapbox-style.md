---
title: STYLE-04：Mapbox / MapLibre GL v8 样式
description: 详解 MapboxStyle::fromFile / fromJson 解析与矢量瓦片渲染应用
---

# STYLE-04：Mapbox / MapLibre GL v8 样式

- **REQ 编号**：`STYLE-04`
- **核心头文件**：`maplite/style/MapboxStyle.h`

## 1. 完整用法示例

```cpp
QString err;
auto mbStyle = maplite::style::MapboxStyle::fromFile(QStringLiteral("style.json"), &err);
if (mbStyle && mbStyle->isValid()) {
    mapWidget->baseMapSource()->setStyle(mbStyle);
    // 或应用到 VectorTileLayer：
    // vectorTileLayer->setMapboxStyle(mbStyle);
}
```
