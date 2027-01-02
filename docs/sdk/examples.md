---
title: 官方使用示例
description: 6 个可独立编译运行的 MapLiteQt SDK C++17/Qt 示例详解与运行说明
---

# 官方使用示例

仓库 [`examples/`](https://github.com/xiantuteng/maplite-qt/tree/main/examples) 目录提供了 6 个精简、独立的 C++17/Qt 示例工程，均可直接通过 `-DMLQT_BUILD_EXAMPLES=ON` 编译运行。

## 一键构建全部示例

```bash
cmake -S . -B build-qt6 -G Ninja -DMLQT_QT_VERSION=6 -DMLQT_BUILD_EXAMPLES=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/qtbase;/opt/homebrew/opt/qttools"
cmake --build build-qt6 --target \
  example_01_quickstart \
  example_02_vector_styles \
  example_03_interactions_edit \
  example_04_layers_offline \
  example_05_3d_terrain_models \
  example_06_controls_export
```

---

## 01 快速开始

- **源码**：`examples/01_quickstart/main.cpp`
- **运行**：`./build-qt6/examples/example_01_quickstart`
- **演示内容**：
  - Qt 5/6 高分屏与 OpenGL 3.3 Core Profile 标准初始化
  - 切换 OSM / Esri 影像 / ArcGIS 街道 / 离线网格底图预设
  - `flyToAnimated()` 平滑飞行定位与缩放按钮
  - 状态栏实时展示光标经纬度、高程与点击位置

## 02 矢量要素、GeoJSON 与符号样式

- **源码**：`examples/02_vector_styles/main.cpp`
- **运行**：`./build-qt6/examples/example_02_vector_styles`
- **演示内容**：
  - `CircleStyle`、`RegularShapeStyle`（五角星）、虚线 `Stroke`、线性渐变 `Fill`、描边光晕 `TextStyle`
  - 运行时调用 `VectorSource::setFeatureStyle()` 高亮与 `clearFeatureStyle()` 恢复
  - 通过 `GeoJsonFormat` 读取 `assets/vector/demo_features.geojson` 并自动 `fitExtent()`
  - 图层级样式函数 `VectorLayer::setStyleFunction()`

## 03 绘制、选择、顶点编辑、平移与测量

- **源码**：`examples/03_interactions_edit/main.cpp`
- **运行**：`./build-qt6/examples/example_03_interactions_edit`
- **演示内容**：
  - `SelectInteraction`、`DrawInteraction`（折线/多边形橡皮筋）、`ModifyInteraction`、`TranslateInteraction`、`MeasureInteraction`（大地测距/测面）
  - 互斥交互模式管理，避免拖拽/点击事件叠加冲突

## 04 多图层、聚簇、热力图与 GPU 批量点

- **源码**：`examples/04_layers_offline/main.cpp`
- **运行**：`./build-qt6/examples/example_04_layers_offline`
- **演示内容**：
  - `ClusterSource` 与 `View` 分辨率联动自动聚簇
  - `HeatmapLayer` 按要素权重渲染连续密度热力图
  - `GpuPointLayer` 批量绘制 1,000 个 GPU 点精灵
  - 右侧 `LayerListModel` 图层管理面板（显隐、重命名、上移/下移）
  - 垂直卷帘对比 `setLayerSwipe()`

## 05 三维地形、3D 模型与 3D Tiles

- **源码**：`examples/05_3d_terrain_models/main.cpp`
- **运行**：`./build-qt6/examples/example_05_3d_terrain_models`
- **演示内容**：
  - `toggleViewMode()` 2D/3D 无缝切换
  - 加载本地 DEM 地形 `assets/terrain/demo_mountain.asc`
  - 加载 3D 模型 `assets/models/landmark_tower.obj` 并监听 `modelClicked`
  - 加载本地 3D Tiles `assets/tiles3d/demo/tileset.json` 并监听 `tiles3DLoaded` / `tiles3DClicked`
  - 开启星空背景 `setStarFieldEnabled()`

## 06 控件、浮层、多图联动与导出

- **源码**：`examples/06_controls_export/main.cpp`
- **运行**：`./build-qt6/examples/example_06_controls_export`
- **演示内容**：
  - `MapSyncGroup` 左右双地图实时联动
  - 内置控件：比例尺、缩放滑块、旋转指南针、鼠标坐标、版权信息
  - `showOverlayPopup()` 地理坐标弹窗
  - 书签保存/跳转、URL 状态查询串序列化
  - `exportImage()` 导出 PNG 与 `exportPdf()` 导出 PDF

---

## 综合交互式 Demo

除上述 6 个最小示例外，仓库还提供覆盖全部 52 项 REQ 能力的桌面综合演示程序：

```bash
./build-qt6/demo-maplite-qt
```

左侧「SDK 功能演示」面板支持分组折叠、按名称/编号搜索、悬停用法提示与一键退出恢复机制。
