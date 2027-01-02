---
title: 高级功能 05：三维地形与 3D 模型（含格式差异）
description: 实战 5 种地形数据源、纯 C++ OBJ/MTL 与 Assimp 支持格式及限制、ModelInstance 姿态控制与射线拾取
---

# 高级功能 05：三维地形与 3D 模型（含格式差异）

- **阶段**：高级功能
- **核心头文件**：`TerrainSource.h`、`ModelLoader.h`、`ModelAsset.h`、`BaseLayer.h`
- **对应示例**：`examples/05_3d_terrain_models/main.cpp`
- **详细参数表**：[三维地形、3D 模型与 3D Tiles 指南](../../guides/3d-terrain-tiles.md)

---

## 1. 加载本地 DEM 与在线地形

![3D 地形渲染效果](../images/terrain_3d.png)

```cpp
// 本地 .asc 或（启用 GDAL 时）.tif / .dem / .hgt
if (mapWidget->loadTerrainFile(QStringLiteral("assets/terrain/demo_mountain.asc"))) {
    mapWidget->setVerticalExaggeration(2.0);
    mapWidget->setViewMode(maplite::ViewMode::Mode3D);
    mapWidget->setPitchDeg(55.0);
}

// 切换地形渲染模式
if (auto tLayer = mapWidget->map()->terrainLayer()) {
    tLayer->setRenderMode(maplite::TerrainRenderMode::Hillshade); // ImageryDrape / Hypsometric / Hillshade
}

// 启用全球在线 Terrarium RGB 高程瓦片
mapWidget->setOnlineTerrainEnabled(true);
// 清除地形
// mapWidget->clearTerrain();
```

## 2. 3D 模型支持格式快速对照

- **零依赖默认兜底 `ObjModelLoader`**：支持 `.obj` + 同目录同名 `.mtl`（指令 `v`/`vn`/`vt`/`usemtl`/`f` 与 `newmtl`/`Ka`/`Kd`/`Ks`/`Ns`），缺失法线自动生成平面法线；**注意：不加载 `.mtl` 中的贴图图片（如 `map_Kd`）**。
- **启用 Assimp（`MLQT_HAVE_ASSIMP=1`）**：`AssimpModelLoader` 优先加载，常见支持 `.glb`、`.gltf`、`.obj`、`.fbx`、`.stl`、`.dae`、`.3ds`、`.ply`、`.blend` 等（取决于链接的 Assimp 构建），提取顶点/法线/UV0/索引及 `AI_MATKEY_COLOR_DIFFUSE` 漫反射色。

## 3. 精细控制 3D 模型姿态与拾取

![3D 模型渲染效果](../images/model_3d.png)

```cpp
#include "maplite/source/ModelLoader.h"

auto asset = maplite::source::loadModelFile(QStringLiteral("assets/models/survey_drone.obj"));
if (asset) {
    auto layer = mapWidget->map()->model3DLayer();
    if (!layer) {
        layer = std::make_shared<maplite::layer::Model3DLayer>();
        layer->setId(QStringLiteral("models"));
        mapWidget->map()->addLayer(layer);
    }
    maplite::source::ModelInstance inst;
    inst.id = QStringLiteral("drone-1");
    inst.lon = 116.40;
    inst.lat = 39.90;
    inst.altitude = 120.0;
    inst.clampToTerrain = false; // false=海拔高度；true=贴地
    inst.scale = 3.0;
    inst.heading = 45.0;
    layer->addInstance(inst, asset);
}

QObject::connect(mapWidget, &maplite::qt::MapWidget::modelClicked, [](const QString& id) {
    qDebug() << "拾取模型 ID:" << id;
});
```

## 4. 验收要点

- 3D 模式下地形带裙边无裂缝，右键拖拽可流畅调整俯仰角与方位角；
- 点击模型可在 2D 与 3D 模式下均准确触发 `modelClicked(id)`。
