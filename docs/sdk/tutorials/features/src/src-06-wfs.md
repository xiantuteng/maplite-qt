---
title: SRC-06：WFS 要素服务请求与 GeoJSON 解析
description: 详解 WfsSource::getFeatureUrl 与 parseGeoJson 的分页、范围筛选与投影转换用法
---

# SRC-06：WFS 要素服务请求与 GeoJSON 解析

- **REQ 编号**：`SRC-06`
- **核心头文件**：`maplite/source/ServiceParsers.h`

## 1. 完整用法示例

```cpp
#include "maplite/source/ServiceParsers.h"

maplite::Extent bbox{116.0, 39.5, 117.0, 40.5};
QString url = maplite::source::WfsSource::getFeatureUrl(
    QStringLiteral("https://ahocevar.com/geoserver/wfs"),
    QStringLiteral("topp:states"),
    QStringLiteral("2.0.0"),
    &bbox,
    QStringLiteral("EPSG:4326"),
    /*count=*/500,
    /*startIndex=*/0,
    QStringLiteral("application/json"));

// 拿到 HTTP 响应 JSON 后直接解析并自动转换为 EPSG:3857
auto features = maplite::source::WfsSource::parseGeoJson(responseBytes, "EPSG:4326", "EPSG:3857");
vectorSource->addFeatures(features);
```
