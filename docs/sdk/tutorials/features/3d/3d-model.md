---
title: 3D-MODEL：3D 模型加载、格式差异、姿态与射线拾取
description: 详解纯 C++ OBJ/MTL 与 Assimp 支持格式差异、ModelInstance HPR 姿态与射线拾取
---

# 3D-MODEL：3D 模型加载与拾取

- **核心头文件**：`maplite/source/ModelLoader.h`、`maplite/source/ModelAsset.h`
- **效果截图**：

![3D 模型渲染效果](../../images/model_3d.png)

- **默认兜底 `ObjModelLoader`**：支持 `.obj` + 同目录同名 `.mtl`（`v`/`vn`/`vt`/`usemtl`/`f`、`newmtl`/`Ka`/`Kd`/`Ks`/`Ns`），**不读取 `.mtl` 贴图图片**。
- **可选 `AssimpModelLoader`（`MLQT_HAVE_ASSIMP=1`）**：常见支持 `.glb`/`.gltf`/`.obj`/`.fbx`/`.stl`/`.dae`/`.3ds`/`.ply`/`.blend` 等。

详见完整参数表：[三维地形、3D 模型与 3D Tiles 指南](../../../guides/3d-terrain-tiles.md)。
