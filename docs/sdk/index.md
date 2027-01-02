---
title: MapLiteQt SDK 使用手册
description: 轻量级纯原生 Qt（Qt 5.15+ / Qt 6）+ OpenGL 3.3 Core 二三维一体地图引擎 SDK 官方开发文档
---

# MapLiteQt SDK 使用手册

> 当前文档版本：**v0.3.1** · 源码仓库：[`xiantuteng/maplite-qt`](https://github.com/xiantuteng/maplite-qt)

**MapLiteQt** 是一款基于 **C++17 + Qt Widgets (`QOpenGLWidget`) + OpenGL 3.3 Core** 的轻量级二三维一体地图引擎 SDK。它提供类似 **OpenLayers** 的直观 C++ API，零 WebView/QML 依赖，开箱即用地支持多源底图、矢量瓦片、动态重投影、要素符号与编辑、倾斜地形、3D 模型与 3D Tiles。

---

## 核心特性

| 能力域 | 说明 |
| :--- | :--- |
| **纯原生 Qt 绑定** | 核心控件 `MapWidget` 直接继承 `QOpenGLWidget`，提供 `Q_PROPERTY`、信号槽与 `LayerListModel`（`QAbstractListModel`），同时兼容 **Qt 5.15 LTS** 与 **Qt 6.x**。 |
| **二三维一体视图** | 共享同一套 `View` 与图层栈，支持 2D 平面正交视图、3D Web Mercator 透视地形与 WGS84 椭球地球模式，平滑飞行动画切换。 |
| **多源与离线瓦片** | 支持在线 XYZ（OSM / Esri / ArcGIS / CARTO / MapLibre / MapTiler）、WMS、WMTS、本地离线目录、`.mbtiles`（栅格/矢量）及断网自动程序化降级。 |
| **动态底图重投影** | 内置 `EPSG:3857`、`EPSG:4326`、`EPSG:3395`、UTM 分带、Equal Earth、Mollweide，支持运行时切换投影并自动重投影已加载底图。 |
| **矢量、格式与符号** | 支持 GeoJSON、MVT v2.1/PBF、WKT、WKB、KML、GPX、IGC、OSM XML、TopoJSON；提供圆形/规则形状/图标/渐变/虚线/描边光晕注记、样式函数与要素动画。 |
| **交互与编辑** | 可插拔 `Select`、`Hover`、`BoxSelect`、`Draw`（橡皮筋实时预览）、`Modify`（顶点编辑与吸附）、`Translate`、`Measure`（大地测距/测面）。 |
| **专题可视化** | 支持点聚合（`ClusterSource`）、热力图（`HeatmapLayer`）、风场/矢量场（`WindFieldLayer`）、GPU 批量点（`GpuPointLayer`）、卷帘与放大镜。 |
| **三维与 3D Tiles** | 支持 Esri `.asc`、灰度/Terrarium PNG、在线高程、GDAL DEM、Assimp/`.obj` 模型与 3D Tiles 1.0/1.1（`b3dm`/`i3dm`/`pnts`/`cmpt`/GLB/glTF）。 |
| **HiDPI 与高性能** | CPU 全程 `double` 精度与相机相对坐标（RTE）防抖动；支持内容像素比自动适配、`@2x` 瓦片缓存隔离、屏幕空间清晰标签与实时帧率 HUD。 |

---

## 架构总览

```mermaid
flowchart TD
    App["Qt Widgets 应用"] --> QtLayer["Qt 绑定层 (maplite::qt)<br/>MapWidget / LayerListModel / MapControls / MapSyncGroup / QtCompat"]
    QtLayer --> Core["核心层 (maplite)<br/>Map / View / Projection / TileGrid / TileReprojector / Overlay / Control"]
    Core --> Layers["图层与数据源层<br/>TileLayer / VectorLayer / VectorTileLayer / TerrainLayer / Model3DLayer / Tile3DLayer<br/>HeatmapLayer / WindFieldLayer / GpuPointLayer / ClusterSource"]
    Core --> Inter["交互层<br/>Select / Hover / BoxSelect / Draw / Modify / Translate / Measure / FeatureAnimator"]
    Layers --> Render["统一 OpenGL 3.3 Core 渲染层 (maplite::render)<br/>MapRenderer / MapCamera / GlobeCamera / Tile3DRenderer / VectorGlRenderer"]
```

---

## 文档导航

- **入门准备**
  - [快速开始](./getting-started.md)：环境要求、CMake 集成、构建测试与第一个地图应用
  - [核心架构与设计原理](./architecture.md)：坐标系、投影、RTE 防抖动、HiDPI 与 Qt 5/6 兼容层
- **分级教程（全功能点：快速入门 → 基础功能 → 高级功能）**
  - [分级教程总览](./tutorials/index.md)：21 篇独立专题与分级实战教程（含真实渲染截图与原理调参）
- **开发指南（参数与格式参考）**
  - [地图与视图](./guides/map-and-view.md)：`Map`、`View`、动画、内边距、约束与投影切换
  - [图层与数据源](./guides/layers-and-sources.md)：底图、离线包、WMS/WMTS、MVT、卷帘、热力图与风场
  - [矢量数据、格式与符号样式](./guides/vector-and-styles.md)：几何、多格式读写、符号样式、聚簇与要素动画
  - [交互、控件与浮层](./guides/interactions-controls-overlays.md)：绘制编辑、测量、内置控件、Overlay 与多图联动
  - [三维地形、模型与 3D Tiles](./guides/3d-terrain-tiles.md)：DEM 地形、模型配准拾取、3D Tiles 与星空模式
  - [导出、状态持久化与性能调优](./guides/export-state-performance.md)：出图/PDF、状态 URL/书签、缓存与帧率优化
- **参考与发布**
  - [API 速查手册](./api-reference.md)：核心类、属性、方法、信号与枚举索引
  - [官方使用示例](./examples.md)：6 个可编译运行的独立示例工程详解
  - [跨平台打包与常见问题](./deployment-and-faq.md)：Windows / Linux / macOS 打包规范与 FAQ
  - [版本更新日志](./changelog.md)：`v0.1.0` – `v0.3.1` 变更记录

---

## 许可与支持

- 源码与 Issue 跟踪：[`xiantuteng/maplite-qt`](https://github.com/xiantuteng/maplite-qt)
- 预编译桌面 Demo 下载：见仓库 [GitHub Releases](https://github.com/xiantuteng/maplite-qt/releases)
