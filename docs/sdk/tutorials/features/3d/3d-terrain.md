---
title: 3D-TERRAIN：三维地形（ASC/PNG/Terrarium/GDAL/在线高程）
description: 详解 5 种地形数据源格式、TerrainRenderMode、高程夸张与真实 3D 截图
---

# 3D-TERRAIN：三维地形

- **核心头文件**：`maplite/source/TerrainSource.h`、`maplite/layer/BaseLayer.h`
- **效果截图**：

![3D 地形渲染效果](../../images/terrain_3d.png)

```cpp
if (mapWidget->loadTerrainFile(QStringLiteral("assets/terrain/demo_mountain.asc"))) {
    mapWidget->setVerticalExaggeration(2.0);
    mapWidget->setViewMode(maplite::ViewMode::Mode3D);
    mapWidget->setPitchDeg(55.0);
}
if (auto tLayer = mapWidget->map()->terrainLayer()) {
    tLayer->setRenderMode(maplite::TerrainRenderMode::Hillshade);
}
```
