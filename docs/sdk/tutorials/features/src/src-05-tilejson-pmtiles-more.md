---
title: SRC-05：TileJSON、Zoomify、IIIF、BingMaps 与 PMTiles
description: 详解 ServiceParsers.h 中 TileJSON、ZoomifySource、IiifSource、BingMaps 与 PmTilesReader v3 的原理与用法
---

# SRC-05：TileJSON、Zoomify、IIIF、BingMaps 与 PMTiles

- **REQ 编号**：`SRC-05`
- **核心头文件**：`maplite/source/ServiceParsers.h`

## 1. 完整用法示例

```cpp
#include "maplite/source/ServiceParsers.h"

// TileJSON
auto info = maplite::source::parseTileJson(tileJsonBytes);
QString tUrl = info.urlForCoord({5, 26, 12});

// Zoomify 超大图金字塔
maplite::source::ZoomifySource zoomify(4096, 4096, 256);
QString zUrl = zoomify.tileUrl("https://example.com/zoomify", 2, 1, 1);

// IIIF Image API
QString iUrl = maplite::source::IiifSource::tileUrl("https://example.com/iiif/img1", 4096, 4096, {2, 1, 1}, 256);

// Bing Maps QuadKey
QString qk = maplite::source::BingMaps::quadkey(26, 12, 5);
QString bUrl = maplite::source::BingMaps::tileUrl("Aerial", 26, 12, 5, "YOUR_KEY");

// PMTiles v3 本地单文件读取（内部压缩支持无压缩与 gzip）
bool ok = false;
auto hdr = maplite::source::PmTilesReader::readHeader("world.pmtiles", &ok);
if (ok && hdr.valid) {
    QByteArray raw = maplite::source::PmTilesReader::readTile("world.pmtiles", {0, 0, 0});
}
```
