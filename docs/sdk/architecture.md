---
title: 核心架构与设计原理
description: 了解 MapLiteQt 的分层架构、坐标系与投影、大坐标防抖动（RTE）、渲染管线与 Qt 5/6 兼容策略
---

# 核心架构与设计原理

本章介绍 MapLiteQt 的核心概念和底层架构约定，帮助你正确使用坐标系、图层、自定义渲染和多线程接口。

---

## 1. 对象模型与分层

MapLiteQt 采用类似 OpenLayers 的面向对象分层设计：

1. **`Map`（容器与事件总线）**：持有唯一的 `View*`、按 `zIndex` 稳定排序的图层栈（`BaseLayer`）、`Overlay`、`Interaction` 和 `Control` 列表。
2. **`View`（视图状态）**：管理 `center`、`zoom`、`rotation`、`pitch`、`mode`（2D/3D）、`projectionCode`、内边距与约束。
3. **`Layer`（图层抽象）**：控制显隐、透明度、缩放范围（`minZoom`/`maxZoom`）、渲染顺序与裁剪范围。
4. **`Source`（数据源）**：负责数据读取、缓存、异步网络请求与变更通知（`changed` / `tileReady` / `featureAdded`）。
5. **`MapWidget`（Qt 控件宿主）**：封装 `QOpenGLWidget`、OpenGL 3.3 Core 渲染器 `MapRenderer`、相机 `MapCamera` 以及透明叠加子控件层（用于控件、浮层、屏幕空间清晰文字与帧率 HUD）。

---

## 2. 坐标系统与投影

- **默认地图投影**：`EPSG:3857`（Web Mercator，单位：米）。
- **经纬度快捷转换**（头文件 `maplite/core/Projection.h`）：

```cpp
#include "maplite/core/Projection.h"

// WGS84 经纬度 -> EPSG:3857 墨卡托坐标
maplite::Coordinate merc = maplite::proj::fromLonLat(116.3974, 39.9093);

// EPSG:3857 墨卡托坐标 -> WGS84 经纬度
maplite::Coordinate lonLat = maplite::proj::toLonLat(merc);

// 任意两个已注册投影之间的坐标/范围转换
maplite::Coordinate utm = maplite::proj::transform(lonLat, "EPSG:4326", "EPSG:32650");
```

- **内置投影列表**（零外部依赖）：
  - `EPSG:3857`：Web Mercator（`1×1` 根瓦片网格）
  - `EPSG:4326`：WGS84 等距经纬度（`2×1` 根瓦片网格）
  - `EPSG:3395`：WGS84 椭球世界墨卡托
  - `EPSG:32601`..`32660` / `EPSG:32701`..`32760`：UTM 北半球/南半球分带
  - `EPSG:8857`（Equal Earth）、`ESRI:54009`（Mollweide）
  - 支持通过 `maplite::proj::registerProjectionFromProj4(code, proj4)` 注册自定义投影
  - 启用 PROJ（`MLQT_HAVE_PROJ=1`）时自动扩展更多 EPSG 投影

> **注意**：`VectorSource` 中存储的要素坐标应与当前地图视图投影保持一致。使用 `GeoJsonFormat`、`WktFormat`、`KmlFormat` 等读取器时，默认会从 `dataProjection = "EPSG:4326"` 自动转换到 `featureProjection = "EPSG:3857"`。

---

## 3. 大坐标防抖动（RTE）

在 Web Mercator 下，地球表面坐标可达 $\pm 2 \times 10^7$ 米，直接转为 GPU 的 `float` 顶点会导致高缩放级别下出现画面抖动与锯齿。MapLiteQt 的解决方案是 **Relative-to-Eye (RTE)**：

- CPU 全程使用 `double` 精度计算地理与投影坐标；
- 每帧以 `View::center`（或 3D 球面模式下的 `ECEF/a`）作为局部世界原点；
- 仅将相对偏移量转为 `float` 送入 GLSL 330 着色器；
- 竖直高程在 Web Mercator 3D 模式下按 `1 / cos(lat)` 进行纬度校正，保持真实地形比例。

---

## 4. 统一渲染管线与绘制约定

- **2D 正交模式**：瓦片网格与屏幕像素严格对齐，矢量要素默认使用屏幕空间 `QPainter` 精确绘制（支持虚线、渐变、图标、文字光晕与实时橡皮筋）。
- **3D 倾斜地形模式**：透视相机（`fovY = 45°`），当 `pitch → 0°` 时比例尺与 2D 一致；矢量面按地形高程细分贴地，矢量线使用屏幕空间等宽三角带并与地形共享深度缓冲。
- **3D 球面模式（3D Tiles）**：基于 WGS84 椭球地球与 `GlobeCamera`，`Tile3DRenderer` 自动从局部 ENU 放置切换为球面放置。

::: warning macOS OpenGL 3.3 Core 重要约束
1. 必须在创建 `QApplication` 之前调用 `QSurfaceFormat::setDefaultFormat(fmt)` 设置 OpenGL 3.3 Core Profile。
2. 禁止在 `paintGL()` 中直接对 `QOpenGLWidget` 使用 `QPainter`；HUD/文字/控件应由 `MapWidget` 的子 `QWidget` 叠加层绘制。
3. 禁止调用线宽大于 `1.0f` 的 `glLineWidth()`；粗线必须使用三角带几何渲染。
:::

---

## 5. HiDPI / Retina 显示适配

MapLiteQt 将逻辑像素与物理内容像素分离：

- **内容像素比**：`effectivePixelRatio() = clamp(devicePixelRatio × userDisplayScale, 1.0, 4.0)`。
- **显示倍率模式**：通过 `MapWidget::setDisplayScaleMode(DisplayScaleMode::Auto | Percent100 | Percent125 | Percent150 | Percent200)` 切换。
- **矢量瓦片重光栅化**：磁盘缓存保存原始 PBF，切换显示倍率时自动按新倍率重新光栅化（256px → 512/768/1024px）。
- **@2x 高分栅格瓦片**：支持 `@2x` 的底图（如 CARTO Voyager）在倍率 ≥ 150% 时自动请求 `@2x` 瓦片并与 1x 隔离缓存。
- **屏幕空间清晰标签**：开启 `setScreenSpaceLabelsEnabled(true)` 后，MVT 注记从位图剥离，改由 `QPainter` 在屏幕空间绘制并自动避让。

---

## 6. Qt 5.15 / Qt 6 兼容层

头文件 `maplite/qt/QtCompat.h` 统一封装了 Qt 5 与 Qt 6 之间的常见 API 差异：

- `configureHighDpi()`：仅在 Qt 5 启用 `AA_EnableHighDpiScaling` 与 `AA_UseHighDpiPixmaps`；
- `getGL33Functions(QOpenGLContext*)`：屏蔽 Qt 5/6 OpenGL 函数工厂差异；
- `mousePos()` / `wheelPos()`：统一鼠标与滚轮事件坐标读取；
- `flipVertical(const QImage&)`：兼容 Qt 6.9+ `flipped()` 与旧版 `mirrored()`。
