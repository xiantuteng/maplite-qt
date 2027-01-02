---
title: SRC-02：WMS 瓦片服务与 GetCapabilities 解析
description: 详解 TileWMSSource 与 MapWidget::addWmsLayer，覆盖 WMS 1.1.1/1.3.0 轴序处理、GetMap 与 GetLegendGraphic
---

# SRC-02：WMS 瓦片服务与 GetCapabilities 解析

- **REQ 编号**：`SRC-02`
- **核心头文件**：`maplite/source/TileWMSSource.h`、`maplite/qt/MapWidget.h`

## 1. 实现原理

`TileWMSSource` 自动合并查询参数（大小写不敏感、不重复追加）；支持 `VERSION=1.1.1`（使用 `SRS`）与 `VERSION=1.3.0`（使用 `CRS`，并对 `EPSG:4326` 自动翻转 BBOX 轴序为 `lat,lon`）。

## 2. 完整用法示例

```cpp
QVariantMap params{
    {QStringLiteral("LAYERS"), QStringLiteral("topp:states")},
    {QStringLiteral("VERSION"), QStringLiteral("1.3.0")},
    {QStringLiteral("FORMAT"), QStringLiteral("image/png")},
    {QStringLiteral("TRANSPARENT"), QStringLiteral("true")},
};
QString id = mapWidget->addWmsLayer(
    QStringLiteral("https://ahocevar.com/geoserver/wms"), params, /*opacity=*/0.8);

// 能力文档解析与图例 URL
auto caps = maplite::source::TileWMSSource::parseCapabilities(xmlBytes);
maplite::source::TileWMSSource wms;
wms.setUrl(QStringLiteral("https://ahocevar.com/geoserver/wms"));
QString legendUrl = wms.getLegendGraphicUrl(QStringLiteral("topp:states"));
```
