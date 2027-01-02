---
title: SRC-OFFLINE：离线瓦片目录与 MBTiles 数据源
description: 详解 OfflineDirectoryTileSource 与 MBTilesTileSource（栅格/矢量包、XYZ↔TMS 行号翻转、读写模式）
---

# SRC-OFFLINE：离线瓦片目录与 MBTiles 数据源

- **核心头文件**：`maplite/source/OfflineDirectoryTileSource.h`、`maplite/source/MBTilesTileSource.h`

## 1. 实现原理

- **`OfflineDirectoryTileSource`**：扫描 `{dir}/{z}/{x}/{y}.{ext}` 目录树，自动计算 `minZoom()`、`maxZoom()` 与 `dataExtent()`。
- **`MBTilesTileSource`**：基于 `Qt::Sql`（SQLite）读取 `metadata` 与 `tiles` 表，内部自动将 XYZ 的 `y` 翻转为 TMS `tile_row = (2^z - 1) - y`。

## 2. 完整用法示例

```cpp
// 1. 离线目录
maplite::source::OfflineDirectoryTileSource dirSrc;
if (dirSrc.open(QStringLiteral("assets/tiles"), QStringLiteral("{z}/{x}/{y}.png"), QStringLiteral("EPSG:3857"))) {
    QImage tile = dirSrc.getTile({0, 0, 0});
}

// 2. MBTiles（只读）
maplite::source::MBTilesTileSource mb;
if (mb.open(QStringLiteral("assets/tiles/demo_raster.mbtiles"))) {
    if (mb.isVector()) {
        QByteArray pbf = mb.getRawTile({0, 0, 0});
    } else {
        QImage img = mb.getRasterTile({0, 0, 0});
    }
}
```
