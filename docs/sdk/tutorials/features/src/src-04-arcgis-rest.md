---
title: SRC-04：ArcGIS REST 瓦片/影像/要素服务
description: 详解 ArcGisRestSource 的元数据 TileGrid 解析、瓦片 URL、影像导出与要素查询/编辑接口
---

# SRC-04：ArcGIS REST 瓦片/影像/要素服务

- **REQ 编号**：`SRC-04`
- **核心头文件**：`maplite/source/ServiceParsers.h`

## 1. 完整用法示例

```cpp
#include "maplite/source/ServiceParsers.h"
using maplite::source::ArcGisRestSource;

// 1. 解析 MapServer 元数据 JSON 生成 TileGrid
bool ok = false;
maplite::TileGrid grid = ArcGisRestSource::tileGridFromMetadata(metadataJson, &ok);

// 2. 生成瓦片 URL 与 ImageServer 导出 URL
QString tileUrl = ArcGisRestSource::tileUrl("https://example.com/arcgis/rest/services/Base/MapServer", {5, 26, 12});
QString exportUrl = ArcGisRestSource::exportImageUrl(
    "https://example.com/arcgis/rest/services/Img/ImageServer", ext3857, 512, 512);

// 3. 要素查询与编辑 JSON 构建
QString qUrl = ArcGisRestSource::featureQueryUrl("https://example.com/.../FeatureServer", 0, {{"where", "1=1"}});
auto features = ArcGisRestSource::parseQueryResponse(queryResponseJson);
```
