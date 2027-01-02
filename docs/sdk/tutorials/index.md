---
title: 分级教程总览（快速入门 / 基础功能 / 高级功能）
description: MapLiteQt SDK v0.3.1 全功能点学习路径，按快速入门、基础功能、高级功能三阶递进编写
---

# 分级教程总览

本教程体系覆盖 **MapLiteQt v0.3.1** 的主要功能点，按照 **快速入门 → 基础功能 → 高级功能** 三个阶段递进编排。每篇教程聚焦对应主题的核心用法、代码示例与注意事项，完整方法签名、默认值与参数表请配套查阅 [开发指南（参数与格式参考）](../guides/map-and-view.md) 及 [API 速查手册](../api-reference.md)。

---

## 第一阶段：快速入门（15–30 分钟上手）

| 教程 | 学习内容 | 对应可运行示例 |
| :--- | :--- | :--- |
| [01. 环境搭建与第一个地图窗口](./01-quick-start/01-environment-and-first-map.md) | 必选/可选依赖、CMake 集成、OpenGL 3.3 Core 与 HiDPI 初始化、首个地图窗口 | `example_01_quickstart` |
| [02. 视图控制、底图切换与飞行定位](./01-quick-start/02-view-and-basemap.md) | `viewMode()`/`setViewMode()`、底图预设、离线降级、缩放/旋转/俯仰、飞行动画与状态栏坐标 | `example_01_quickstart` |
| [03. 添加首个点线面要素与点击弹窗](./01-quick-start/03-first-vector-and-popup.md) | `VectorSource` + `VectorLayer`、点线面基础样式、点击拾取与 `Overlay` 气泡弹窗 | `example_02_vector_styles` / `example_06_controls_export` |

---

## 第二阶段：基础功能（覆盖日常 GIS 业务开发）

| 教程 | 学习内容 | 对应核心类 |
| :--- | :--- | :--- |
| [01. 投影坐标变换与底图动态重投影](./02-basic/01-projection-and-reprojection.md) | 内置投影、`fromLonLat`/`toLonLat`、`transform`、Proj4 自定义投影、`TileGrid`、`TileReprojector` | `ProjectionRegistry`、`TileGrid`、`TileReprojector` |
| [02. 图层栈、图层面板与裁剪卷帘](./02-basic/02-layers-and-layer-panel.md) | `BaseLayer` 通用属性、`LayerGroup`、`LayerListModel`、几何/范围/视口裁剪、卷帘与放大镜 | `BaseLayer`、`LayerGroup`、`LayerListModel` |
| [03. 多源瓦片、离线包与 OGC 服务](./02-basic/03-tile-and-ogc-sources.md) | XYZ、离线目录、MBTiles、PMTiles、WMS、WMTS、ArcGIS REST、WFS、UTFGrid、Zoomify、IIIF、Bing | `XYZTileSource`、`MBTilesTileSource`、`TileWMSSource` 等 |
| [04. 矢量几何、多格式读写与符号样式](./02-basic/04-vector-formats-and-styles.md) | 8 种几何类型、9 种格式读写、全部符号结构体、多样式叠加与运行时样式修改 | `GeoJsonFormat`、`WktFormat`、`Style`、`VectorSource` |
| [05. 交互、绘制橡皮筋、编辑与测量](./02-basic/05-interactions-and-editing.md) | 导航开关、选择/悬停/框选、绘制橡皮筋、顶点编辑（含吸附）、平移与大地测距/测面 | `Select` / `Draw` / `Modify` / `Translate` / `MeasureInteraction` |
| [06. 内置控件、Overlay 浮层与多图联动](./02-basic/06-controls-overlays-and-sync.md) | 8 种内置控件、自定义控件宿主、9 种 Overlay 锚点与 `MapSyncGroup` 多图联动 | `ControlHost`、`Overlay`、`MapSyncGroup` |
| [07. 导出出图、状态持久化与书签](./02-basic/07-export-state-and-bookmarks.md) | `renderToImage`/PNG/PDF/按比例尺出图、JSON 状态、URL 深链接与视角书签 | `MapWidget` 导出与状态 API |

---

## 第三阶段：高级功能（专题可视化、自定义渲染与三维地球）

| 教程 | 学习内容 | 对应核心类 |
| :--- | :--- | :--- |
| [01. 自定义绘制图层深度教程](./03-advanced/01-custom-layers.md) | 三种自定义绘制方式对比、`MapCamera` 与 `VectorStyleRenderer::projectPoint` 坐标投影、Canvas 瓦片与性能规范 | `setCustomLayerRenderer`、`addCanvasTileLayer`、`setCustomFeatureRenderer` |
| [02. 样式表达式、Mapbox 样式与富文本注记](./03-advanced/02-expressions-mapbox-and-richtext.md) | 声明式 JSON 表达式、矢量瓦片 Mapbox Style v8 渲染与 HTML 子集富文本注记 | `StyleExpression`、`MapboxStyle`、`RichText` |
| [03. 点聚合（ClusterSource）](./03-advanced/cluster-source.md) | 两阶段贪心聚簇原理、质心与 `distancePx`/`minDistancePx` 调参、真实截图 | `ClusterSource` |
| [04. 热力图（HeatmapLayer）](./03-advanced/heatmap-layer.md) | 高斯核密度原理、色带 LUT、`radiusPx`/`blur`/`maxIntensity` 调参、真实截图 | `HeatmapLayer` |
| [05. 风场 / 矢量场（WindFieldLayer）](./03-advanced/wind-field-layer.md) | 双线性采样、欧拉 6 步流线积分、`density`/`lineLengthPx`/`speedRange` 调参、真实截图 | `WindFieldLayer` |
| [06. GPU 批量点（GpuPointLayer）](./03-advanced/gpu-point-layer.md) | OpenGL / CPU 双渲染路径、选型对比、`color`/`pointSize`/`usePointSize` 调参、真实截图 | `GpuPointLayer` |
| [07. 要素路径与逐帧动画（FeatureAnimator）](./03-advanced/feature-animator.md) | 定时器驱动、路径插值、缓动、逐帧索引与确定性推进、真实截图 | `FeatureAnimator` |
| [04. 栅格样式、山体阴影、STAC 与 Zarr 数据立方](./03-advanced/04-raster-style-stac-and-zarr.md) | 单幅影像重采样、拉伸/波段/色带、`hillshade`/`flood`、STAC/Sentinel Hub/时序镶嵌与 Zarr v2 | `ImageTileSource`、`RasterStyle`、`StacClient`、`ZarrArray` |
| [05. 三维地形与 3D 模型（含格式差异）](./03-advanced/05-3d-terrain-and-models.md) | 5 种地形源格式、纯 C++ OBJ/MTL vs Assimp 支持格式与限制、`ModelInstance` 姿态与射线拾取 | `TerrainSource`、`ModelLoader`、`Model3DLayer` |
| [06. 3D Tiles 1.0/1.1 与星空交互](./03-advanced/06-3d-tiles-and-starfield.md) | 局部 ENU 与 WGS84 椭球模式、鉴权请求头、缓存/LOD/内存预算调优、命令行验证与星空天体交互 | `Tile3DSource`、`Tile3DLayer` |
| [07. HiDPI 优化、性能诊断与跨平台发布](./03-advanced/07-hidpi-performance-and-packaging.md) | 显示倍率与 `@2x` 缓存、屏幕空间清晰标签、帧率 HUD、定位/朝向注入、Windows/Linux/macOS 打包与 CI 验证 | `FrameRateMonitor`、`QtCompat`、打包脚本 |

---

## 全量功能点独立教程索引（1 功能点 = 1 篇教程）

按 SDK 领域覆盖全部 **52 项 REQ 能力** 与扩展功能（共 **57 篇**独立功能教程 + 上述分级路径）：

### 视图与投影（VIEW）
- [VIEW-01：视图动画与平滑飞行](./features/view/view-01-animation.md)
- [VIEW-02：视图内边距与范围/缩放约束](./features/view/view-02-padding-constraints.md)
- [VIEW-03：多投影切换与底图动态重投影](./features/view/view-03-projections-reproj.md)
- [VIEW-04：自定义瓦片网格与 HiDPI 显示倍率](./features/view/view-04-tilegrid-hidpi.md)
- [VIEW-05：视图生命周期事件与显式渲染调度](./features/view/view-05-events-render.md)

### 图层与专题渲染（LAYER）
- [LAYER-01：多瓦片图层叠加与透明混合](./features/layer/layer-01-multi-tile-blend.md)
- [LAYER-02：图层裁剪、卷帘对比与放大镜](./features/layer/layer-02-clip-swipe-magnifier.md)
- [LAYER-03：Canvas 瓦片 / 自定义图层 / 网格调试](./03-advanced/01-custom-layers.md)
- [LAYER-04：热力图（HeatmapLayer）](./03-advanced/heatmap-layer.md)
- [LAYER-05：GPU 批量点（GpuPointLayer）](./03-advanced/gpu-point-layer.md)
- [LAYER-06：矢量瓦片图层（VectorTileLayer）](./features/layer/layer-06-vector-tile-layer.md)
- [LAYER-07：风场 / 矢量场（WindFieldLayer）](./03-advanced/wind-field-layer.md)
- [LAYER-GROUP：图层组管理（LayerGroup）](./features/layer/layer-group.md)

### 数据源与服务（SRC）
- [SRC-01：自定义瓦片源、缓存与指数退避重试](./features/src/src-01-xyz-cache-retry.md)
- [SRC-02：WMS 瓦片服务与 GetCapabilities 解析](./features/src/src-02-wms.md)
- [SRC-03：WMTS 能力文档与 KVP/RESTful URL 生成](./features/src/src-03-wmts.md)
- [SRC-04：ArcGIS REST 瓦片/影像/要素服务](./features/src/src-04-arcgis-rest.md)
- [SRC-05：TileJSON、Zoomify、IIIF、BingMaps 与 PMTiles](./features/src/src-05-tilejson-pmtiles-more.md)
- [SRC-06：WFS 要素服务请求与 GeoJSON 解析](./features/src/src-06-wfs.md)
- [SRC-07：UTFGrid 交互属性瓦片查询](./features/src/src-07-utfgrid.md)
- [SRC-OFFLINE：离线瓦片目录与 MBTiles 数据源](./features/src/src-offline-dir-mbtiles.md)

### 栅格与影像（RAS）
- [RAS-01：整幅配准影像图层（ImageTileSource）](./features/ras/ras-01-image-layer.md)
- [RAS-02：数据瓦片与像元数值查询（DataTile）](./features/ras/ras-02-datatile.md)
- [RAS-03：栅格样式（色带/拉伸/波段/亮度对比度）](./features/ras/ras-03-raster-style.md)
- [RAS-04：STAC、Sentinel Hub 与时序影像镶嵌](./features/ras/ras-04-stac-sentinel-timeseries.md)
- [RAS-05：GeoZarr / Zarr v2 数据立方读取](./features/ras/ras-05-geozarr.md)
- [RAS-06：栅格运算、分形噪声与等高线提取](./features/ras/ras-06-raster-ops-contours.md)
- [RAS-07：山体阴影与海平面淹没模拟](./features/ras/ras-07-hillshade-flood.md)

### 数据与格式（DATA）
- [DATA-01：多格式矢量数据读写（9 种格式）](./features/data/data-01-vector-formats.md)
- [DATA-02：几何运算（缓冲/平滑/面积/长度/经纬网）](./features/data/data-02-geometry-ops.md)
- [DATA-03：要素路径与逐帧动画（FeatureAnimator）](./03-advanced/feature-animator.md)
- [DATA-04：点聚合（ClusterSource）](./03-advanced/cluster-source.md)

### 样式与注记（STYLE）
- [STYLE-01：声明式样式表达式与要素过滤](./features/style/style-01-expression-filter.md)
- [STYLE-02：点线面符号、渐变填充与图标滤镜](./features/style/style-02-symbols-gradient-icon.md)
- [STYLE-03：注记样式与标签避让](./features/style/style-03-labels-declutter.md)
- [STYLE-04：Mapbox / MapLibre GL v8 样式](./features/style/style-04-mapbox-style.md)
- [STYLE-05：自定义要素渲染回调](./features/style/style-05-custom-feature-renderer.md)
- [STYLE-06：富文本注记（RichText）](./features/style/style-06-richtext.md)
- [STYLE-EDIT：运行时修改单个要素样式](./features/style/style-edit-runtime.md)
- [STYLE-DRAW：交互式绘制与橡皮筋实时预览](./features/style/style-draw-rubberband.md)

### 交互与编辑（INT）
- [INT-01：选择、悬停与框选交互](./features/int/int-01-select-hover-box.md)
- [INT-02：顶点编辑（吸附）与要素平移](./features/int/int-02-modify-translate.md)
- [INT-03：导航手势开关与锚点缩放](./features/int/int-03-navigation.md)
- [INT-04：定位注入、设备朝向与文件拖放](./features/int/int-04-geo-orientation-drop.md)
- [INT-05：平面与大地测距/测面](./features/int/int-05-measure.md)
- [INT-06：自定义命中测试与自定义交互](./features/int/int-06-custom-hittest-interaction.md)

### 控件与浮层（UI）
- [UI-01：控件宿主与四角布局（ControlHost）](./features/ui/ui-01-control-host.md)
- [UI-02：内置地图控件](./features/ui/ui-02-builtin-controls.md)
- [UI-03：Overlay 地理坐标浮层、弹窗与气泡提示](./features/ui/ui-03-overlay-popup.md)
- [UI-04：多地图同步联动（MapSyncGroup）](./features/ui/ui-04-map-sync.md)
- [UI-05：无障碍摘要与键盘导航](./features/ui/ui-05-accessibility.md)

### 导出与状态（EXP）
- [EXP-01：导出 PNG/JPEG/PDF 与按比例尺出图](./features/exp/exp-01-export.md)
- [EXP-02：状态持久化、URL 深链接与视角书签](./features/exp/exp-02-state-bookmarks.md)

### 三维与地球（3D）
- [3D-TERRAIN：三维地形（ASC/PNG/Terrarium/GDAL/在线高程）](./features/3d/3d-terrain.md)
- [3D-MODEL：3D 模型加载、格式差异、姿态与射线拾取](./features/3d/3d-model.md)
- [3D-TILES：3D Tiles 1.0/1.1（局部 ENU 与球面模式）](./features/3d/3d-tiles.md)
- [STARFIELD：3D 星空背景与天体交互](./features/3d/starfield.md)
