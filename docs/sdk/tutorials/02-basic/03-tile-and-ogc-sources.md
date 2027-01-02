---
title: 基础功能 03：多源瓦片、离线包与 OGC 服务
description: 全面演示 XYZ、离线目录、MBTiles、PMTiles、WMS、WMTS、ArcGIS REST、WFS、UTFGrid、Zoomify、IIIF 与 BingMaps 的使用
---

# 基础功能 03：多源瓦片、离线包与 OGC 服务

- **阶段**：基础功能
- **核心头文件**：`XYZTileSource.h`、`OfflineDirectoryTileSource.h`、`MBTilesTileSource.h`、`TileWMSSource.h`、`TileWMTSSource.h`、`ServiceParsers.h`

---

## 1. 自定义 XYZ 瓦片源、重试与缓存

```cpp
auto* base = mapWidget->baseMapSource();
base->setUrlTemplate(QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png"));
base->setRetryBackoff(500, 30000);     // 失败指数退避（初始 500ms，上限 30s）
base->setMemoryCacheCapacity(256);     // 内存 LRU 瓦片数
base->setDiskCacheEnabled(true);       // 启用本地 MBTiles 磁盘缓存
base->setCacheDirectory(QStringLiteral("/tmp/maplite-cache"));

// 弱网或离线部署时预加载指定范围
base->preloadExtent(maplite::Extent::world3857(), /*minZoom=*/0, /*maxZoom=*/2, /*priority=*/0.0);
```

使用 MapTiler 等需 Key 的矢量底图预设时：

```cpp
base->setApiKey(QStringLiteral("YOUR_API_KEY"));
base->setPreset(maplite::source::BaseMapPreset::MapTilerVector);
```

## 2. 离线瓦片目录 / MBTiles / PMTiles

```cpp
// A. 离线目录瓦片（XYZ/TMS）
#include "maplite/source/OfflineDirectoryTileSource.h"
maplite::source::OfflineDirectoryTileSource offline;
if (offline.open(QStringLiteral("assets/tiles"), QStringLiteral("{z}/{x}/{y}.png"), QStringLiteral("EPSG:3857"))) {
    QImage img = offline.getTile({0, 0, 0});
}

// B. MBTiles 单文件（自动区分栅格与矢量 PBF，自动翻转 TMS tile_row）
#include "maplite/source/MBTilesTileSource.h"
maplite::source::MBTilesTileSource mbtiles;
if (mbtiles.open(QStringLiteral("assets/tiles/demo_raster.mbtiles"))) {
    QImage img = mbtiles.isVector() ? QImage() : mbtiles.getRasterTile({0, 0, 0});
}

// C. PMTiles v3 读取
#include "maplite/source/ServiceParsers.h"
bool ok = false;
auto header = maplite::source::PmTilesReader::readHeader(QStringLiteral("world.pmtiles"), &ok);
if (ok && header.valid) {
    QByteArray tileBytes = maplite::source::PmTilesReader::readTile(
        QStringLiteral("world.pmtiles"), {0, 0, 0});
}
```

## 3. OGC WMS 与 WMTS

```cpp
// 快速叠加 WMS 图层（1.3.0 自动处理 EPSG:4326 轴序翻转）
QVariantMap params{
    {QStringLiteral("LAYERS"), QStringLiteral("topp:states")},
    {QStringLiteral("VERSION"), QStringLiteral("1.3.0")},
    {QStringLiteral("FORMAT"), QStringLiteral("image/png")},
    {QStringLiteral("TRANSPARENT"), QStringLiteral("true")},
};
QString wmsId = mapWidget->addWmsLayer(
    QStringLiteral("https://ahocevar.com/geoserver/wms"), params, /*opacity=*/0.8);

// WMTS Capabilities 解析与 URL 生成
#include "maplite/source/TileWMTSSource.h"
maplite::source::TileWMTSSource wmts;
wmts.loadCapabilitiesXml(capabilitiesXmlBytes);
QString kvpUrl = wmts.getKvpTileUrl("layer", "default", "image/png", "GoogleMapsCompatible", {5, 26, 12});
```

## 4. ArcGIS REST、WFS 与其他解析器

```cpp
#include "maplite/source/ServiceParsers.h"

// ArcGIS REST 导出瓦片/查询要素
QString agsTile = maplite::source::ArcGisRestSource::tileUrl("https://.../MapServer", {5, 26, 12});
QString wfsUrl  = maplite::source::WfsSource::getFeatureUrl("https://.../wfs", "ns:layer");

// UTFGrid 交互属性查询
auto grid = maplite::source::UtfGrid::parse(utfGridJson, 256);
QVariantMap props = grid.queryAtPixel(128, 128);

// Bing Maps QuadKey
QString qk = maplite::source::BingMaps::quadkey(26, 12, 5);

// Zoomify 超大图金字塔 URL
maplite::source::ZoomifySource zoomify(4096, 4096, 256);
QString zUrl = zoomify.tileUrl(QStringLiteral("https://example.com/zoomify"), 2, 1, 1);

// IIIF Image API 瓦片 URL
QString iiifUrl = maplite::source::IiifSource::tileUrl(
    QStringLiteral("https://example.com/iiif/img1"), 4096, 4096, {2, 1, 1}, 256);
```

## 5. 验收要点

- 离线目录与 `demo_raster.mbtiles` 无需网络即可正确读出瓦片；
- WMS 1.1.1 生成 `SRS`、1.3.0 生成 `CRS` 且参数合并无重复。
