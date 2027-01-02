---
title: 三维地形、3D 模型与 3D Tiles 指南
description: 详细说明支持的 3D 模型格式（OBJ/MTL、Assimp、glTF/GLB、3D Tiles）、地形数据源格式、完整方法参数表及代码示例
---

# 三维地形、3D 模型与 3D Tiles 指南

本章全面说明 MapLiteQt 三维能力的 **支持格式清单**、**方法参数说明**、**材质/渲染行为差异** 与 **完整示例代码**。

---

## 1. 3D 模型支持格式详解

MapLiteQt 中 3D 模型加载有两条独立管线：
1. **单模型加载管线**（`maplite::source::loadModelFile()` / `MapWidget::loadModelFile()`）：用于在地图指定经纬度放置建筑物、塔台、无人机等单实例模型；
2. **3D Tiles 管线**（`Tile3DSource` / `MapWidget::load3DTiles()`）：用于大规模城市建筑群、倾斜摄影、点云与实例化模型。

### 1.1 单模型支持格式与加载器差异

| 加载器 / 方式 | 依赖条件 | 支持的文件扩展名 | 几何与材质提取能力 |
| :--- | :--- | :--- | :--- |
| **`ObjModelLoader`**<br/>（内置纯 C++，默认兜底） | 零外部依赖，始终可用 | `.obj`（大小写不敏感）<br/>+ 同目录同名 `.mtl` | **OBJ 指令**：`v`（顶点）、`vn`（法线）、`vt`（UV）、`usemtl`（子网格材质切换）、`f`（多边形面片，支持负相对索引与扇形三角化）。<br/>**MTL 指令**：`newmtl`、`Ka`（环境光）、`Kd`（漫反射）、`Ks`（镜面光）、`Ns`（高光指数）。<br/>**法线兜底**：缺失 `vn` 时自动计算平面法线。<br/>**限制**：内置纯 C++ OBJ 加载器**不读取 `.mtl` 中的贴图图片（如 `map_Kd`）**，`diffuseTexture` 为空。 |
| **`AssimpModelLoader`**<br/>（优先使用） | CMake 检测到 Assimp 且 `MLQT_HAVE_ASSIMP=1` | 由当前链接的 Assimp 构建决定，常见包括：<br/>`.glb`、`.gltf`、`.obj`、`.fbx`、`.stl`、`.dae`（COLLADA）、`.3ds`、`.ply`、`.blend` 等 | 调用 `Assimp::Importer::ReadFile()` 并启用预处理：`aiProcess_Triangulate`（三角化）、`aiProcess_GenSmoothNormals`（平滑法线）、`aiProcess_PreTransformVertices`（预变换节点）、`aiProcess_FlipUVs`（翻转 UV）。<br/>提取顶点位置、法线、第 0 套 UV、三角索引以及材质漫反射颜色（`AI_MATKEY_COLOR_DIFFUSE`）。 |

::: tip 加载优先级说明
`maplite::source::loadModelFile(path)` 会按以下顺序尝试：
1. 若编译时启用了 `MLQT_HAVE_ASSIMP=1`，优先调用 `AssimpModelLoader::load(path)`；
2. 若 Assimp 不可用或加载失败，且 `path` 以 `.obj` 结尾（不区分大小写），回退到内置 `ObjModelLoader::load(path)`；
3. 以上均失败时返回 `nullptr`。
:::

### 1.2 3D Tiles 管线支持格式

| 内容格式 | 扩展名 / 魔数 | 说明 |
| :--- | :--- | :--- |
| **Tileset 描述文件** | `tileset.json` | 显式瓦片树、包围体（`box` / `sphere` / `region`）、节点 `transform`、`refine`（`ADD` / `REPLACE`）、1.1 `contents`、外部 tileset 引用 |
| **Batched 3D Model** | `.b3dm` | 内嵌 GLB/glTF 2.0 网格，支持批表/要素表头解析 |
| **Instanced 3D Model** | `.i3dm` | 实例化网格与每实例变换矩阵（`instanceTransforms`） |
| **Point Cloud** | `.pnts` | 点云位置、RGB/RGBA 颜色与可选法线 |
| **Composite** | `.cmpt` | 复合瓦片（容器内嵌套多个 `b3dm`/`i3dm`/`pnts`） |
| **原生 glTF 2.0** | `.glb` / `.gltf` | **内置轻量解析器**（不依赖 Assimp）：支持节点变换、`POSITION`/`NORMAL`/`TEXCOORD_0`/`COLOR_0`、`baseColorFactor`、`baseColorTexture`、`alphaMode`（`OPAQUE`/`MASK`/`BLEND`）、`doubleSided`、`CESIUM_RTC`、`asset.gltfUpAxis`（Y/Z）、外部资源并发预取 |
| **Draco 压缩网格** | `KHR_draco_mesh_compression` | 需编译时检测到 Draco 且 `-DMLQT_ENABLE_DRACO=ON`（`MLQT_HAVE_DRACO=1`）；未启用时返回明确的错误文本 |

> **重要提示**：预编译官方 Release 包为保持开箱即用，默认**不启用** GDAL / Assimp / PROJ / Draco。若你的项目需要加载 `.fbx` / `.stl` / `.dae` 等非 `.obj` 单模型或 Draco 压缩 3D Tiles，请在本地编译时安装对应依赖并重新配置 CMake。

---

## 2. 3D 模型加载、姿态控制与拾取

### 2.1 `MapWidget::loadModelFile` / `removeModel`

```cpp
bool MapWidget::loadModelFile(const QString& path, double lon, double lat);
bool MapWidget::removeModel(const QString& id);
```

| 参数 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `path` | `const QString&` | — | 本地模型文件路径（`.obj` 或 Assimp 支持格式） |
| `lon` | `double` | — | 放置位置的 WGS84 经度（度，`-180..180`） |
| `lat` | `double` | — | 放置位置的 WGS84 纬度（度，`-90..90`） |
| `id` | `const QString&` | — | 已加载模型实例 ID（由 `modelLoaded(id, path)` 信号返回） |
| **返回值** | `bool` | — | 加载/移除成功返回 `true`，失败返回 `false` |

**相关信号**：
- `void modelLoaded(const QString& id, const QString& path)` — 模型加载并加入 `Model3DLayer` 后触发；
- `void modelClicked(const QString& id)` — 射线拾取（3D）或锚点命中（2D）模型后触发。

### 2.2 精细控制姿态与材质（`ModelInstance` + `Model3DLayer`）

若需要控制 **缩放比例、航向/俯仰/翻滚角（HPR）、海拔高度、是否贴地、初始显隐**，请直接调用 `maplite::source::loadModelFile()` 并写入 `Model3DLayer`：

```cpp
#include "maplite/layer/BaseLayer.h"
#include "maplite/source/ModelAsset.h"
#include "maplite/source/ModelLoader.h"

auto asset = maplite::source::loadModelFile(QStringLiteral("assets/models/survey_drone.obj"));
if (!asset) {
    return;
}

auto modelLayer = mapWidget->map()->model3DLayer();
if (!modelLayer) {
    modelLayer = std::make_shared<maplite::layer::Model3DLayer>();
    modelLayer->setId(QStringLiteral("custom-models"));
    modelLayer->setName(QStringLiteral("自定义 3D 模型"));
    modelLayer->setZIndex(20);
    mapWidget->map()->addLayer(modelLayer);
}

maplite::source::ModelInstance inst;
inst.id = QStringLiteral("drone-01");
inst.name = QStringLiteral("巡检无人机");
inst.assetPath = asset->sourcePath;
inst.lon = 116.40;
inst.lat = 39.90;
inst.altitude = 120.0;        // 相对海平面或地形（米）
inst.clampToTerrain = false;  // false = 使用 altitude 绝对高度；true = 贴地
inst.scale = 3.0;             // 等比缩放系数
inst.heading = 45.0;          // 航向角（度）
inst.pitch = 0.0;             // 俯仰角（度）
inst.roll = 0.0;              // 翻滚角（度）
inst.visible = true;
inst.selected = false;

modelLayer->addInstance(inst, asset);
```

#### `ModelInstance` 完整字段表

| 字段 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `id` | `QString` | `""` | 实例唯一标识，用于拾取回调与 `removeInstance(id)` |
| `name` | `QString` | `""` | 显示名称 |
| `assetPath` | `QString` | `""` | 模型源文件路径 |
| `lon` / `lat` | `double` | `0.0` | 锚点 WGS84 经纬度（度） |
| `altitude` | `double` | `0.0` | 海拔高度（米），`clampToTerrain=false` 时生效 |
| `clampToTerrain` | `bool` | `true` | 是否自动采样地形并贴地放置 |
| `scale` | `double` | `1.0` | 等比缩放系数（渲染时自动按 `1/cos(lat)` 做墨卡托纬度校正） |
| `heading` / `pitch` / `roll` | `double` | `0.0` | 欧拉姿态角（度） |
| `visible` | `bool` | `true` | 实例显隐开关 |
| `selected` | `bool` | `false` | 选中高亮状态 |

---

## 3. 地形（Terrain）支持格式与 API

### 3.1 地形数据源格式对照表

| 类名 | 依赖条件 | 支持格式 / 编码 | 说明 |
| :--- | :--- | :--- | :--- |
| `AsciiGridTerrainSource` | 内置纯 C++ | Esri ASCII Grid（`.asc`） | 解析 `ncols`/`nrows`/`xllcorner`/`yllcorner`/`cellsize`/`nodata_value` |
| `HeightmapTerrainSource` | 内置纯 C++ | 灰度 PNG / **Terrarium RGB** PNG | Terrarium 解码：`h = R*256 + G + B/256 - 32768` |
| `GdalTerrainSource` | `MLQT_HAVE_GDAL=1` | GeoTIFF（`.tif`）、`.dem`、`.hgt` 等 GDAL 栅格 | 支持投影变换与 NoData 处理 |
| `OnlineTerrainSource` | 内置 + 网络 | 在线 **Terrarium RGB** PNG 瓦片 | 默认 AWS Terrarium 瓦片源，支持内存 + MBTiles 磁盘缓存 |
| `ProceduralTerrainSource` | 内置纯 C++ | 程序化 FBM 全球地形 | 无外部文件时的演示/测试高程源 |

### 3.2 `MapWidget` 地形方法参数

| 方法签名 | 参数说明 | 返回值 |
| :--- | :--- | :--- |
| `bool loadTerrainFile(const QString& path)` | `path`：本地地形文件路径（先尝试 `AsciiGridTerrainSource`，失败且启用 GDAL 时再尝试 `GdalTerrainSource`） | 成功返回 `true` |
| `void clearTerrain()` | 清除当前本地或在线地形，发出 `onlineTerrainChanged(false)` | `void` |
| `bool onlineTerrainEnabled() const` / `void setOnlineTerrainEnabled(bool enabled)` | 获取或启停全球在线高程瓦片 | `bool` / `void` |
| `void setOnlineTerrainUrlTemplate(const QString& urlTemplate)` | 模板须包含 `{z}/{x}/{y}` 占位符，使用 Terrarium RGB 编码 | `void` |
| `double verticalExaggeration() const` / `void setVerticalExaggeration(double v)` | 获取或设置高程夸张倍率（默认 `1.5`，常用 `1.0..5.0`） | `double` / `void` |

### 3.3 `HeightmapTerrainSource::load` 参数说明

```cpp
bool HeightmapTerrainSource::load(const QImage& image,
                                  const Extent& extentWgs84,
                                  Encoding encoding,
                                  float minElev = 0.f,
                                  float maxElev = 1000.f);
```

| 参数 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `image` | `const QImage&` | — | 灰度或 Terrarium RGB 高度图 |
| `extentWgs84` | `const Extent&` | — | 高度图覆盖的 WGS84 经纬度范围 `[minLon, minLat, maxLon, maxLat]` |
| `encoding` | `Encoding` | — | `Encoding::Grayscale` 或 `Encoding::Terrarium` |
| `minElev` / `maxElev` | `float` | `0.f` / `1000.f` | 仅 `Grayscale` 编码使用：像素 `0..255` 线性映射的高程区间（米） |

### 3.4 `TerrainLayer` 渲染模式

```cpp
auto terrainLayer = mapWidget->map()->terrainLayer();
terrainLayer->setVerticalExaggeration(2.5);
terrainLayer->setRenderMode(maplite::TerrainRenderMode::Hypsometric);
```

- `TerrainRenderMode::ImageryDrape`：影像瓦片贴地（默认）
- `TerrainRenderMode::Hypsometric`：按高程分段设色
- `TerrainRenderMode::Hillshade`：山体阴影光照渲染

---

## 4. 3D Tiles 完整参数与示例

### 4.1 `MapWidget::load3DTiles`

```cpp
bool MapWidget::load3DTiles(
    const QString& urlOrLocalPath,
    double anchorLon = qQNaN(),
    double anchorLat = qQNaN(),
    const QHash<QString, QString>& headers = QHash<QString, QString>());
```

| 参数 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `urlOrLocalPath` | `const QString&` | — | 本地 `tileset.json` 路径或在线 `http(s)://.../tileset.json` URL |
| `anchorLon` | `double` | `qQNaN()` | 局部 ENU 模式下的锚点经度（度）；`NaN` 时自动取 tileset 根节点包围体中心 |
| `anchorLat` | `double` | `qQNaN()` | 局部 ENU 模式下的锚点纬度（度）；`NaN` 时自动取根节点中心 |
| `headers` | `const QHash<QString, QString>&` | `{}` | 自定义 HTTP 请求头（如 `Authorization`、`Cookie`） |
| **返回值** | `bool` | — | 已成功创建源并发起异步加载返回 `true`；空 URL 返回 `false` |

### 4.2 `Tile3DSource` 与 `Tile3DLayer` 进阶参数

| 类 | 方法（Getter / Setter 配对） | 参数 / 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `Tile3DSource` | `url()` / `setUrl(const QString&)` | URL | 远程 `tileset.json` 地址 |
| `Tile3DSource` | `setLocalPath(const QString& path)` | 本地路径 | 设置本地 `tileset.json` 文件路径 |
| `Tile3DSource` | `token()` / `setToken(const QString& token)` | `token` | 追加认证令牌 |
| `Tile3DSource` | `setHeaders(const QHash<QString, QString>&)` | 请求头映射 | 自定义 HTTP 请求头 |
| `Tile3DSource` | `diskCacheEnabled()` / `setDiskCacheEnabled(bool)` | 默认 `true` | 是否启用本地磁盘缓存 |
| `Tile3DSource` | `cacheDirectory()` / `setCacheDirectory(const QString&)` | 空=默认目录 | 缓存根目录 |
| `Tile3DSource` | `memoryBudgetMB()` / `setMemoryBudgetMB(int mb)` | 默认 `256` | 内存 LRU 上限（MB）；可见及在途瓦片会被固定，不会被淘汰 |
| `Tile3DSource` | `pinnedTiles()` / `setPinnedTiles(const QSet<QString>&)` | 瓦片 ID 集合 | 固定可见瓦片，防止被内存预算回收 |
| `Tile3DSource` | `setMaxConcurrentRequests(int n)` | 默认 `12` | 最大并发网络请求数 |
| `Tile3DSource` | `setParseThreadCount(int n)` | 默认 `4` | 异步解析线程池线程数 |
| `Tile3DSource` | `setRetryBackoff(int initialMs, int maxMs)` | `500`, `30000` | 失败指数退避重试参数（ms） |
| `Tile3DSource` | `setMaxRetries(int maxRetries)` | 默认 `-1`（不限） | 最大重试次数 |
| `Tile3DLayer` | `hasAnchor()` / `setAnchor(double lon, double lat, double heightM)` | `heightM=0.0` | 局部 ENU 放置锚点 |
| `Tile3DLayer` | `useGlobePlacement()` / `setUseGlobePlacement(bool)` | 默认 `false` | `false`=2D 倾斜 ENU；`true`=WGS84 椭球地球（切换 2D/3D 自动联动） |
| `Tile3DLayer` | `maxScreenSpaceError()` / `setMaxScreenSpaceError(int px)` | 默认 `16`（≥1） | LOD 屏幕空间误差阈值（越小越精细，负载越高） |
| `Tile3DLayer` | `maxVisibleTiles()` / `setMaxVisibleTiles(int n)` | 默认 `512`（≥1） | 单帧最大可见瓦片上限 |
| `Tile3DLayer` | `pointSize()` / `setPointSize(float px)` | 默认 `2.0f`（≥1.0） | `pnts` 点云点精灵尺寸（像素） |
| `Tile3DLayer` | `polygonOffsetEnabled()` / `setPolygonOffsetEnabled(bool)` | 默认 `true` | 避免占位父瓦片与子瓦片 z-fighting |
| `Tile3DLayer` | `memoryBudgetMB()` / `setMemoryBudgetMB(int mb)` | 默认 `256`（≥16） | 图层级内存预算 |

### 4.3 信号与命令行验证工具

- **信号**：
  - `tiles3DLoaded(const QString& sourceUrl, int tileCount)`
  - `tiles3DLoadFailed(const QString& error)`
  - `tiles3DClicked(const QString& layerId, const QString& tileId, double lon, double lat, double elevation)`
- **手动渲染截图工具**：
  ```bash
  MLQT_TILES3D_HEADERS="Authorization: Bearer TOKEN" \
    ./build-qt6/manual_3dtiles_render <url或本地路径> out.png 3d 116.40 39.90 15 55
  ```
- **性能基准工具**：
  ```bash
  ./build-qt6/benchmark_3dtiles assets/tiles3d/demo/tileset.json 3d
  ```

---

## 5. 星空与星系交互

| 方法 / 信号 | 说明 |
| :--- | :--- |
| `bool starFieldEnabled() const` / `void setStarFieldEnabled(bool enabled)` | 获取或开启/关闭 3D 星空背景渲染 |
| `bool starFieldInteractive() const` / `void setStarFieldInteractive(bool enabled)` | 获取或启用/禁用天体悬停与点击交互 |
| `signal celestialHovered(id, name, info)` | 光标悬停到天体时触发 |
| `signal celestialClicked(id, name, info)` | 点击天体时触发 |
