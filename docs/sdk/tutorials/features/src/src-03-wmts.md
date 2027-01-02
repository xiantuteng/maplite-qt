---
title: SRC-03：WMTS 能力文档与 KVP/RESTful URL 生成
description: 详解 TileWMTSSource 的 GetCapabilities 解析、KVP/RESTful 瓦片地址生成及 TileMatrixSet 转 TileGrid
---

# SRC-03：WMTS 能力文档与 KVP/RESTful URL 生成

- **REQ 编号**：`SRC-03`
- **核心头文件**：`maplite/source/TileWMTSSource.h`

## 1. 实现原理

`TileWMTSSource` 解析 WMTS 1.0 XML 中的 `Layer` 与 `TileMatrixSet`，可按 `scaleDenominator` 换算出兼容 MapLiteQt 的 `TileGrid` 分辨率数组，并支持 KVP 与 RESTful 两种请求模式。

## 2. 完整用法示例

```cpp
maplite::source::TileWMTSSource wmts;
if (wmts.loadCapabilitiesXml(capabilitiesXmlBytes)) {
    QString kvpUrl = wmts.getKvpTileUrl(
        "layer", "default", "image/png", "GoogleMapsCompatible", {5, 26, 12});
    QString restUrl = wmts.getRestTileUrl(
        "layer", "default", "image/png", "GoogleMapsCompatible", "5", 12, 26);
    auto caps = wmts.capabilities();
    if (!caps.tileMatrixSets.isEmpty()) {
        maplite::TileGrid grid = maplite::source::TileWMTSSource::tileGridFor(caps.tileMatrixSets.first());
    }
}
```
