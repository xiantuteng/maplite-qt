---
title: 基础功能 01：投影坐标变换与底图动态重投影
description: 掌握内置投影转换、Proj4 自定义投影注册、自定义 TileGrid 与 TileReprojector 客户端重投影
---

# 基础功能 01：投影坐标变换与底图动态重投影

- **阶段**：基础功能
- **核心头文件**：`maplite/core/Projection.h`、`maplite/core/TileGrid.h`、`maplite/reproj/TileReprojector.h`

---

## 1. 常用坐标与范围转换

```cpp
#include "maplite/core/Projection.h"

// WGS84 <-> EPSG:3857 快捷转换
maplite::Coordinate merc = maplite::proj::fromLonLat(116.3974, 39.9093);
maplite::Coordinate ll   = maplite::proj::toLonLat(merc);

// 任意已注册投影之间转换（内置 3857 / 4326 / 3395 / UTM 32601..32760 / 8857 / ESRI:54009）
maplite::Coordinate utm50n = maplite::proj::transform(
    maplite::Coordinate{116.3974, 39.9093}, "EPSG:4326", "EPSG:32650");

// 范围转换（沿每条边采样，避免高纬变形漏算）
maplite::Extent ext4326{116.0, 39.5, 117.0, 40.5};
maplite::Extent ext3857 = maplite::proj::transformExtent(ext4326, "EPSG:4326", "EPSG:3857");
```

## 2. 运行时动态切换视图投影

切换投影时，`View` 自动变换中心点并折算分辨率，已加载底图经 `TileReprojector` 自动完成重投影：

```cpp
mapWidget->setProjectionCode(QStringLiteral("EPSG:4326"));  // WGS84 等距经纬度
mapWidget->setProjectionCode(QStringLiteral("EPSG:3395"));  // 世界墨卡托
mapWidget->setProjectionCode(QStringLiteral("EPSG:32650")); // UTM 50N
mapWidget->setProjectionCode(QStringLiteral("EPSG:8857"));  // Equal Earth 等积世界投影
mapWidget->setProjectionCode(QStringLiteral("ESRI:54009")); // Mollweide
mapWidget->setProjectionCode(QStringLiteral("EPSG:3857"));  // 恢复默认 Web Mercator

// 读取当前投影
QString currentCode = mapWidget->map()->view()->projectionCode();
```

## 3. 注册自定义 Proj4 投影

```cpp
QString err;
bool ok = maplite::proj::registerProjectionFromProj4(
    QStringLiteral("CUSTOM:EQE"),
    QStringLiteral("+proj=eqearth +R=6371008.7714"),
    &err);
```

支持的参数子集：`+proj=eqearth|moll|merc|longlat` 与 `+R`。启用 `MLQT_HAVE_PROJ=1` 时还可扩展更多 EPSG 投影。

## 4. 自定义 `TileGrid` 与底图重投影原理

```cpp
#include "maplite/core/TileGrid.h"

// 创建 512px、最大层级 18 的自定义 XYZ 网格
maplite::TileGrid grid512 = maplite::TileGrid::createXYZ(
    maplite::Extent::world3857(), /*maxZoom=*/18, /*tileSize=*/512);
mapWidget->baseMapSource()->setTileGrid(grid512);

// 直接使用 TileReprojector 对单张目标瓦片进行重投影
#include "maplite/reproj/TileReprojector.h"
maplite::reproj::TileReprojector reproj;
maplite::reproj::ReprojectRequest req;
req.srcProjection = QStringLiteral("EPSG:3857");
req.dstProjection = QStringLiteral("EPSG:4326");
req.srcGrid = maplite::TileGrid::createForProjection(req.srcProjection);
req.dstGrid = maplite::TileGrid::createForProjection(req.dstProjection);
req.dstCoord = {2, 2, 1};
req.tileSize = 256;

QImage dstTile = reproj.reproject(req, [&](const maplite::TileCoord& srcCoord) {
    return mapWidget->baseMapSource()->getTile(srcCoord);
});
```

## 5. 验收要点

- 切换到 `EPSG:4326` / `EPSG:3395` / `EPSG:8857` 后底图形状正确变化，中心经纬度保持不变；
- `transform(toLonLat(fromLonLat(x, y)), ...)` 往返误差在亚米级以内。
