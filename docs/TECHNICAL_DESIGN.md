# MapLiteQt 技术方案与实施规划

> 基于 Qt Widgets（`MapWidget : QOpenGLWidget`）+ OpenGL 3.3 Core 的 OpenLayers 风格 C++ 地图组件  
> 支持 2D/3D 双模式、地形、3D 模型、XYZ/离线/矢量瓦片、已加载底图动态重投影

**文档版本**：1.1  
**约束确认**：Qt Widgets 主绑定（不支持 QML）、Web Mercator 3D 透视地形、Qt ≥ 5.15、每完成一功能即配套 QtTest  
**本机验证环境**：Qt 5.15.18 / Qt 6.11.2、Assimp 6.0.5、GDAL 3.12.4、PROJ 9.8.1、zlib 1.2.12、CMake + Ninja + Clang C++17

---

## 一、总体目标与约束规格

### 1.1 需求边界

1. **OpenLayers 风格 C++ API**：提供 `Map` / `View` / `Layer` / `Source` / `Feature` / `Geometry` / `Style` / `Projection` / `TileGrid` / `Format` 核心抽象。
2. **Qt Widgets 原生绑定**：以 `MapWidget : QOpenGLWidget` + `QObject` / `Q_PROPERTY` / 信号槽 / `LayerListModel : QAbstractListModel` 为主绑定形态，**不依赖 QML**。
3. **Qt 版本兼容性**：全面兼容 **Qt 5.15 LTS 及以上**（覆盖 Qt 5.15.18 与 Qt 6.11.2）。
4. **二维 / 三维工作模式**：
   - 2D 平面正交视图与 3D **Web Mercator 透视地形模式**；
   - 共享同一套 `View` 与图层体系，支持带平滑动画的 2D/3D 无缝切换与状态同步。
5. **多源底图与离线/矢量瓦片**：
   - 可配置在线 XYZ 瓦片源（OpenStreetMap、Esri World Imagery、ArcGIS World Street），断网或超时时自动无缝降级为内置程序化离线网格底图；
   - 支持加载本地离线目录瓦片（XYZ/TMS）与 `.mbtiles` 单文件离线包（Raster & Vector MBTiles）；
   - 支持 **矢量瓦片（MVT v2.1 / PBF / GeoJSON）** 解析、按源图层样式路由、2D/3D 渲染与点击要素查询；
   - 支持 **已加载底图动态重投影**（如 `EPSG:3857` ↔ `EPSG:4326` / `EPSG:3395` / `EPSG:32650` 等）。
6. **地形加载与 3D 渲染**：支持 Esri ASCII Grid (`.asc`)、灰度/Terrarium RGB PNG 高度图、GDAL 栅格 DEM（`.tif/.dem/.hgt`）与程序化地形；提供 Tile-Aligned 带裙边网格、影像贴地、高程设色、山体阴影与实时高程查询。
7. **3D 模型加载与交互**：支持 Assimp 多格式（`.glb/.gltf/.obj/.fbx/.stl/.dae`）及内置纯 C++ `.obj/.mtl` 兜底加载；按经纬度与贴地/海拔进行地理配准、纬度校正缩放、Blinn-Phong 光照与 3D 射线拾取。
8. **测试驱动节奏**：每完成一个核心功能模块，即编写并运行对应的 `QtTest` 单元测试并接入 `CTest`。

### 1.2 核心技术选型

| 维度 | 选型与说明 |
| :--- | :--- |
| **语言标准** | C++17（兼顾 Qt 5.15 与 Qt 6 头文件兼容） |
| **Qt 模块依赖** | `Core`、`Gui`、`Widgets`、`Network`、`Sql`（SQLite 驱动支持 MBTiles）、`Test`（Qt 6 额外链接 `OpenGL`、`OpenGLWidgets`） |
| **压缩与空间库** | 必选：`ZLIB`（gzip 解压/压缩 MVT）；可选自适应：`GDAL`（GeoTIFF/DEM）、`Assimp`（多格式 3D 模型）、`PROJ`（扩展 EPSG 重投影） |
| **渲染引擎** | `QOpenGLWidget` + **OpenGL 3.3 Core Profile** 统一 2D/3D 管线 |
| **空间参考与 3D 形态** | `EPSG:4326` ↔ `EPSG:3857`；3D 为 Web Mercator 透视地形（非 Globe） |
| **防抖动坐标系** | CPU 全程 `double` 精度，每帧以 `View::center` 为局部世界原点（RTE / Camera-Relative）送入 GPU `float` |
| **第三方策略** | CMake 自动探测 `HAVE_GDAL` / `HAVE_ASSIMP` / `HAVE_PROJ`；缺失时降级到内置纯 C++ 实现 |

### 1.3 渲染方案选型结论

| 方案 | 结论 |
| :--- | :--- |
| **A：`QOpenGLWidget` + 自研 OpenGL 3.3 Core** | **采用**：完全可控瓦片金字塔、DEM 动态网格、影像贴地与大坐标防抖动；2D/3D 切换平滑；跨平台 |
| B：Qt Quick 3D | 备选：对 GIS 大坐标精度、瓦片 LOD 与 2D 像素对齐控制力较弱 |
| C：QtWebEngine 内嵌 OpenLayers + Cesium | 不采用：非真正 C++ 实现，内存开销大 |

---

## 二、系统分层架构

```mermaid
flowchart TD
    App["Qt Widgets 桌面应用 / Demo GUI"] --> QtBind

    subgraph QtBind["Qt 绑定与兼容层 (maplite::qt)"]
        Compat["QtCompat.h (Qt 5.15 / Qt 6 API 桥接)"]
        MW["MapWidget (QOpenGLWidget + Q_PROPERTY + Signals/Slots + Child-Widget HUD)"]
        LM["LayerListModel (QAbstractListModel)"]
    end

    QtBind --> CoreMap

    subgraph CoreMap["OpenLayers 核心控制层 (maplite::)"]
        Map["Map (图层栈管理 / 信号转发)"]
        View["View (2D/3D 状态 / 多投影中心与尺度换算)"]
        Proj["ProjectionRegistry & TileGrid (3857 / 4326 / 3395 / UTM + 可选 PROJ)"]
        Reproj["TileReprojector (自适应网格瓦片重投影 + 缓存)"]
        Inter["Interaction (拖拽/缩放/3D轨道/拾取)"]
    end

    CoreMap --> Layers

    subgraph Layers["图层与数据源层 (maplite::layer / maplite::source / maplite::format)"]
        TL["TileLayer + XYZ / OfflineDirectory / MBTiles / Procedural"]
        VTL["VectorTileLayer + VectorTileSource + MvtFormat (v2.1 + zlib) / GeoJSON"]
        VL["VectorLayer + VectorSource + GeoJsonFormat + Ear-Clipping"]
        TER["TerrainLayer + TerrainSource (ASC / PNG-Terrarium / GDAL / Procedural)"]
        ML["Model3DLayer + ModelLoader (Assimp + OBJ/MTL 兜底)"]
    end

    Layers --> Render

    subgraph Render["统一 OpenGL 3.3 Core 渲染层 (maplite::render)"]
        Cam["MapCamera (2D 正交 / 3D 透视轨道 / 射线拾取 / 视锥裁剪)"]
        Mesh["TerrainMeshBuilder (Tile-Aligned + 法线 + 防裂缝裙边)"]
        Pick["RayPicker (Ray-AABB 3D 模型拾取)"]
        GL["MapRenderer (4 套 GLSL 330 着色器 + 纹理/网格/模型 GPU 缓存)"]
    end
```

---

## 三、关键模块详细技术设计

### 3.1 Qt 5.15 / Qt 6 兼容层（`QtCompat.h`）

- **CMake 双版本探测**：支持 `MLQT_QT_VERSION=AUTO|6|5`，分别探测 Qt6（含 `OpenGL` / `OpenGLWidgets`）或 Qt5 5.15。
- **API 差异封装**：
  - `getGL33Functions(QOpenGLContext*)`：Qt 6 使用 `QOpenGLVersionFunctionsFactory`；Qt 5.15 使用 `versionFunctions<>()`。
  - `mousePos` / `wheelPos`：统一鼠标与滚轮坐标读取。
  - `flipVertical`：Qt 6.9+ 用 `flipped(Qt::Vertical)`，否则 `mirrored(false, true)`。
  - `configureHighDpi()`：仅在 Qt 5 设置 `AA_EnableHighDpiScaling` / `AA_UseHighDpiPixmaps`。
- **macOS OpenGL 3.3 Core 约束**：
  - 在构建 `QApplication` 前设置默认 `QSurfaceFormat`（OpenGL 3.3 Core）；
  - **禁止在 `paintGL()` 内对 `QOpenGLWidget` 直接使用 `QPainter`**，HUD 通过透明子 `QWidget` 叠加；
  - **禁止 `glLineWidth(w)` 且 `w > 1.0f`**，粗线以三角带几何渲染。

### 3.2 核心类型与投影（`maplite::` / `maplite::proj`）

```text
maplite::Coordinate          { double x, y, z; bool hasZ; }
maplite::Extent              width/height/center/contains/intersects/expand/empty/world3857/world4326
maplite::TileCoord           { int z, x, y; }
maplite::TileGrid            origin/extent/resolutions/tileSize；tileExtent / tileRangeForExtent / zoomForResolution
maplite::proj::Projection    code/extent/units/canWrapX/tileGrid
maplite::proj::ProjectionRegistry  注册表 + 变换对 + 经 WGS84 中转
```

- **内置投影（零外部依赖）**：
  - `EPSG:3857`：Web Mercator（`1×1` 根瓦片网格）；
  - `EPSG:4326`：WGS84 等距经纬度（`2×1` 根瓦片网格，`[-180,-90,180,90]`）；
  - `EPSG:3395`：WGS84 椭球世界墨卡托；
  - `EPSG:32601..32660` / `EPSG:32701..32760`：WGS84 UTM 南北分带。
- **可选 PROJ 9**（`MLQT_HAVE_PROJ`）：按 EPSG 代码动态注册扩展投影。
- **换算**：`resolution = INITIAL_RESOLUTION / pow(2, zoom)`，`INITIAL_RESOLUTION ≈ 156543.033928 m/px`（3857）；`mercatorScaleAtLat(lat) = cos(lat)`。

### 3.3 视图、地图与图层（`View` / `Map` / `layer::*`）

- **`View`**：`center`、`zoom(0–22)`、`rotation`、`pitch`（2D 强制 0°，3D 限制 0°–75°）、`mode(Mode2D/Mode3D)`、`projectionCode`；`setProjection()` 时自动变换中心并折算分辨率；`fitExtent()`。
- **`Map`**：持有 `View*` 与按 `zIndex` 排序的图层栈；转发图层变更触发重绘。
- **图层类型**：`TileLayer`、`VectorLayer`、`VectorTileLayer`、`TerrainLayer`、`Model3DLayer`（均继承 `BaseLayer`：`id/name/visible/opacity/zIndex/minZoom/maxZoom`）。
- **`LayerListModel`**：`QAbstractListModel` 绑定图层列表，支持勾选显隐、透明度、上下移动。

### 3.4 在线瓦片、离线瓦片（`maplite::source`）

1. **`XYZTileSource`**
   - 预设：OSM / Esri World Imagery / ArcGIS World Street / OfflineGrid；
   - URL 模板：`{z}/{x}/{y}/{-y}/{s}`；
   - 内存 LRU（默认 256）+ 磁盘缓存 + `QNetworkAccessManager`（并发上限 8、超时 5s）；
   - 断网/失败：`ProceduralTileGenerator` 生成 256×256 网格底图。
2. **`OfflineDirectoryTileSource`**：扫描 `{dir}/{z}/{x}/{y}.{ext}`，自动发现 `minZoom`/`maxZoom`/`dataExtent()`，可指定源投影。
3. **`MBTilesTileSource`**：`Qt::Sql` + `QSQLITE`；解析 `metadata` 与 `tiles`（XYZ↔TMS `tile_row` 翻转）；支撑栅格与矢量包。

### 3.5 已加载底图动态重投影（`maplite::reproj`）

复刻 OpenLayers 客户端瓦片重投影管线：

1. 目标投影瓦片 `(dstProj, dstZ, x, y)` → 反投影得到源范围与最佳 `srcZ`；
2. 从已加载 `TileSource` 取源瓦片（缓存优先，缺失则异步补齐后刷新）；
3. `17×17` 控制网格精确反投影，误差 > 0.5px 时递归细分；双线性重采样写入 `ReprojectedTileCache`；
4. `View::setProjection()` 切换时，中心点/缩放联动，底图、矢量、地形、模型全部按新投影对齐。

适用场景：

- **场景 A**：已加载底图运行时切换投影（如 3857 → 4326 / 3395 / 32650）；
- **场景 B**：异源投影叠加（源投影 ≠ 视图投影时 `TileLayer` 透明重投影）。

### 3.6 矢量数据与矢量瓦片（`maplite::format` / `maplite::geom`）

- **几何**：`Point` / `LineString` / `Polygon`（耳切三角化）及 `Multi*` / `Circle` / `GeometryCollection`；`Feature` + `Style`。
- **要素样式与符号（`style::Style` / `VectorStyleRenderer`）**：
  - 点符号：`CircleStyle`、`RegularShapeStyle`（圆/方/三角/菱形/五边形/六边形/星形/十字/X/Plus/通用 points+radius2）、`IconStyle`（本地文件、qrc、data URI、QImage；缩放/旋转/锚点/位移/透明度/着色）；
  - 线面：`Fill`（纯色/纹理图案）、`Stroke`（线宽、`lineDash`/`lineDashOffset`、端点与连接样式）、洞、MultiPolygon、Circle 几何；
  - 注记：`TextStyle`（字体、填充、描边光晕、背景框与内边距、偏移/旋转、对齐、沿折线排布）；
  - 样式叠加：`Feature::setStyle(s)` / `setStyles()`、`VectorLayer::setStyle()` / `setStyles()` / `setStyleFunction()` / `setMultiStyleFunction()`，支持 `zIndex`、图层组透明度/显隐递归与图层缩放范围；
  - 运行时修改要素符号样式：`VectorSource::setFeatureStyle(id, style)` / `setFeatureStyles(id, styles)` / `clearFeatureStyle(id)`，自动发出 `featureChanged`/`changed` 并触发重绘；
  - 绘制交互橡皮筋：`DrawInteraction` 提供 `sketchStyle()`、`vertices()`、`cursor()`、`sketchChanged()` 与 `featureStyle(s)`，`MapWidget` 实时绘制草图虚线、顶点句柄与跟随光标的弹性预览段（点/线/面/圆）；
  - 屏幕空间 `QPainter` 绘制（平面/俯视视图），命中测试会按显式点符号半径扩展像素容差；
  - 倾斜地形贴地（C 方案）：`VectorGlRenderer` 在 GPU 上绘制线/面几何——面按地形高程细分缓存三角网、线使用屏幕空间等宽三角形带（顶点着色器按像素扩张，支持虚线/斜接），与地形共享深度缓冲并带深度偏移，随坡面起伏并被山体遮挡；点符号与文字注记由 `VectorStyleRenderer::paintSymbols()` 按地形高程投影后以屏幕空间 billboard 叠加；网格缓存基于 `VectorSource::revision()` / `VectorLayer::styleRevision()` 与地形版本失效；平面或俯视视图仍走屏幕空间 `QPainter` 叠加，橡皮筋保持屏幕空间实时预览；地形渲染增加视锥瓦片剔除、每帧网格构建时间预算、密集采样倾斜视域与在线高程队列去抖。
- **`GeoJsonFormat`**：FeatureCollection 解析/导出，坐标按 `dataProjection` → `featureProjection` 变换。
- **`MvtFormat`（MVT v2.1）**：
  - 零外部 Protobuf 代码生成依赖，内置 Wire 解析（Varint / ZigZag / Length-Delimited）；
  - 自动检测 GZIP 魔数并经 `zlib` 解压；
  - 解析 `Tile → Layer → Feature` 命令流；提供 `encode()` 便于往返测试。
- **`VectorTileSource` / `VectorTileLayer`**：在线 XYZ、离线目录、Vector MBTiles；按 `sourceLayer` 路由样式；3D 贴地渲染与点击查询。

### 3.7 地形（`TerrainSource` & `TerrainMeshBuilder`）

统一接口：`sampleElevation(lon, lat, outElev)`、`extentWgs84()`、`revision()`。

| 实现 | 说明 |
| :--- | :--- |
| `AsciiGridTerrainSource` | 纯 C++ 解析 Esri `.asc` |
| `HeightmapTerrainSource` | 灰度 PNG + Terrarium RGB（`h = R*256 + G + B/256 - 32768`） |
| `GdalTerrainSource` | `HAVE_GDAL`：GeoTIFF/DEM/HGT + 投影变换 |
| `ProceduralTerrainSource` | FBM/多频程序化全球地形 |

- 3D 下每可见瓦片生成 \(N \times N\)（如 33×33）网格，双线性采样高程 × `verticalExaggeration`；
- 中心差分法线 + 四边 **裙边（Skirts）** 防裂缝；
- 渲染模式：`ImageryDrape` / `Hypsometric` / `Hillshade` / 线框。

### 3.8 3D 模型（`ModelLoader` & `RayPicker`）

- **Assimp**（`HAVE_ASSIMP`）+ **ObjModelLoader** 兜底；
- 实例属性：`lon/lat/altitude/clampToTerrain/scale/heading/pitch/roll`；
- 变换：局部偏移 × HPR × 纬度米制校正（`/cosφ`）；Y-up → Z-up；
- Blinn-Phong 光照；Ray-AABB 拾取；2D 锚点屏幕命中。

### 3.9 3D Tiles（`maplite::source::Tiles3D` / `render::Tile3DRenderer`）

- **坐标基础**：`core/Ecef.h` 提供 WGS84 椭球、ECEF↔大地坐标、ENU 基；`core/Mat4d.h` 提供列主序双精度 4×4 矩阵。所有瓦片变换在 CPU 双精度合成，GPU 只接收瓦片局部 `float` 顶点与相机相对矩阵（RTE）。
- **解析**：`TilesetParser` 解析 `tileset.json`（box/sphere/region、transform、refine、1.1 `contents`、外部 tileset、节点索引）；`TileContentParser` 解析 `b3dm`/`i3dm`/`pnts`/`cmpt` 及原始 GLB/glTF；内置 `GltfLoader` 支持节点变换、POSITION/NORMAL/TEXCOORD_0/COLOR_0、baseColor 因子/纹理、alphaMode、doubleSided、`CESIUM_RTC`，对不支持的 `extensionsRequired` 明确报错。
- **加载**：`Tile3DSource` 使用 `QNetworkAccessManager` + 自有 `QThreadPool` 异步解析、磁盘缓存（按 URL 哈希）、请求优先级队列、并发上限、失败指数退避重试、内存 LRU 预算；支持本地文件/目录与在线服务（token/headers 可配）。
- **LOD**：`Tile3DTraversal` 按 `geometricError` 与包围体到相机距离计算 SSE，支持 `ADD`/`REPLACE`、父瓦片占位、视锥裁剪、最大可见瓦片/深度限制，输出渲染列表与请求优先级列表。
- **渲染**：`Tile3DRenderer` 管理 GPU VAO/VBO/EBO/纹理缓存与每帧上传预算；网格/实例化/点云着色器支持纹理、alpha mask/blend、双面、顶点色、简化光照；不透明/透明分通道并按距离排序；`MapRenderer` 在 2D 倾斜路径调用 `draw2D`，在 3D 球面路径调用 `drawGlobe`。
- **放置模式**：`LocalEnu` 将 ECEF 转为锚点 ENU 并按 `1/cos(lat)` 映射到现有 Web Mercator 局部场景；`Globe` 使用 WGS84 椭球地球（`ellipsoidPointFromLonLat`，半径 1 对应 ECEF/a）与 `GlobeCamera`，2D/3D 切换自动切换放置模式并失效场景包围体缓存。
- **图层与 API**：`LayerType::Tile3D`、`Tile3DLayer`；`MapWidget::load3DTiles(urlOrPath, anchorLon, anchorLat)`、`clear3DTiles()`、`tile3DSource()`；信号 `tiles3DLoaded`、`tiles3DLoadFailed`、`tiles3DClicked`；支持 2D/3D 拾取与 3D 球面点击/光标经纬度修正。
- **在线示例**：`https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json`（免费公开示例，无需 token）；本地演示 `assets/tiles3d/demo/tileset.json`。
- **测试**：`test_3dtiles` 覆盖 Ecef/ENU、局部放置、tileset/b3dm/i3dm/pnts/cmpt/GLB、外部 tileset、遍历与本地/在线加载；`manual_3dtiles_render` 用于渲染截图验证。

### 3.10 统一渲染与 `MapWidget`（`maplite::render` / `maplite::qt`）

#### 大坐标防抖动（RTE）

每帧以 `View::center` 为原点，仅将相对偏移转为 `float` 入 GPU；竖直高程除以 \(\cos(\mathrm{lat}_{center})\) 保持真实比例。

#### 相机（`MapCamera`）

- **2D**：正交投影，像素与瓦片对齐；
- **3D**：透视 `fovY=45°`，距离 \(D = H_{px}\cdot resolution / (2\tan(fovY/2))\)，使 `pitch→0°` 时与 2D 比例尺一致；
- `screenToRay` / `screenToGroundMercator` 支撑 3D 粘地拖拽。

#### 着色器（GLSL 330 Core）

1. `sky`：天空渐变  
2. `terrain_tile`：2D 瓦片 / 3D 地形贴图 + 光照 + 设色 + 雾 + 线框  
3. `vector`：矢量要素改由 `VectorStyleRenderer` 在屏幕空间以 `QPainter` 绘制（符号/虚线/填充/注记）  
4. `model3d`：Blinn-Phong + 选中高亮 + 雾  

#### HiDPI / Retina 显示

- **像素比**：`effectivePixelRatio = clamp(devicePixelRatio × displayScale, 1, 4)`，驱动瓦片光栅化分辨率与 GL 点/线尺寸。
- **显示倍率**：`MapWidget::DisplayScaleMode`（Auto/100/125/150/200）；矢量与占位瓦片字号 = `basePx × 内容像素比 × 显示倍率`。
- **栅格缩放偏移**：栅格底图按 `round(log2(显示倍率))` 请求更低层级瓦片并放大显示，矢量源与离线网格偏移为 0。
- **@2x 与缓存**：CARTO Voyager 在像素比 ≥1.5 时请求 `@2x` 瓦片，`sourceId` 追加 `@2x` 以隔离磁盘缓存；矢量瓦片磁盘缓存保存原始 PBF，按当前像素比重新光栅化。
- **纹理质量**：瓦片纹理使用 `GL_LINEAR_MIPMAP_LINEAR` + `glGenerateMipmap`，检测到扩展时启用各向异性过滤（上限 8）。
- **屏幕空间标签**：`XYZTileSource` 解析 MVT 点要素文字并缓存；`MapRenderer` 在 2D（MVP 投影）与 3D（球面投影 + 背面剔除）收集 `ScreenLabel`，`MapWidget::drawScreenLabels` 用 `QPainter` 绘制，带碰撞避让、白色光晕，最多 200 条。
- **纹理预算**：显示倍率变化时纹理数量预算按 `max(64, 256 / r²)` 调整，避免高分屏显存膨胀。
- **帧率 HUD**：`FrameRateMonitor` 统计 `paintGL()` 帧间隔（指数平滑，空闲间隔 >0.5s 不计入）并保留最近 120 帧历史；`MapWidget::drawFpsHud` 在视图右上角绘制当前 FPS、帧耗时（ms）及帧率曲线（≥55 绿 / ≥30 黄 / 其余红），可用 `fpsDisplayEnabled` 开关（Demo 工具栏“帧率”）。

#### `MapWidget` 对外接口（摘要）

- **属性**：`viewMode`、`centerLon/Lat`、`zoom`、`rotationDeg`、`pitchDeg`、`verticalExaggeration`、`displayScalePercent`、`screenSpaceLabelsEnabled`、`fpsDisplayEnabled`
- **槽**：`setViewMode`、`toggleViewMode`、`zoomIn/Out`、`flyTo`、`fitExtent`、`loadTerrainFile`、`loadModelFile`、`setBaseMapPreset`、`setDisplayScaleMode`、`setDisplayScalePercent`、`setScreenSpaceLabelsEnabled`
- **信号**：`viewChanged`、`modeChanged`、`cursorGeoMoved`、`featureClicked`、`modelClicked`、`mapClicked`、`terrainLoaded`、`modelLoaded`

---

## 四、工程目录结构

```text
demo-maplite-qt/
├── CMakeLists.txt
├── README.md
├── docs/
│   └── TECHNICAL_DESIGN.md          # 本文件
├── include/maplite/
│   ├── core/       # Types, Coordinate, Extent, TileGrid, Projection, View, Map
│   ├── geom/       # Geometry (Point/LineString/Polygon)
│   ├── feature/    # Style, Feature, GeoJsonFormat
│   ├── format/     # MvtFormat
│   ├── reproj/     # TileReprojector
│   ├── source/     # XYZ / OfflineDirectory / MBTiles / Vector / VectorTile / Terrain / Model*
│   ├── layer/      # BaseLayer 及各类图层
│   ├── render/     # MapCamera, TerrainMeshBuilder, RayPicker, MapRenderer, VectorStyleRenderer
│   └── qt/         # QtCompat, LayerListModel, MapWidget
├── src/            # 与 include 对应实现
├── demo/           # 桌面演示 / 交互验证程序
├── scripts/
│   └── verify_all.sh            # Qt5+Qt6 一键全量验证
├── assets/
│   ├── tiles/      # 离线 XYZ / demo_raster.mbtiles / demo_vector.mbtiles
│   ├── vector/     # demo_features.geojson, marker_pin.png
│   ├── terrain/    # demo_mountain.asc
│   └── models/     # landmark_tower / modern_building / survey_drone (.obj+.mtl)
└── tests/          # 按步骤配套的 QtTest + test_functional_verification（接入 CTest）
```


---

## 五、分步实施与测试验证计划

严格遵循 **「实现功能 → 编写 QtTest → `ctest --output-on-failure` 通过 → 下一步」**。

| 步骤 | 功能模块 | 配套测试 | 状态 |
| :--- | :--- | :--- | :--- |
| **Step 1** | CMake、QtCompat、`Coordinate`/`Extent`/`TileGrid`/多投影注册表 | `test_compat_and_projection` | **已完成** |
| **Step 2** | Geometry、Feature、Style、GeoJSON、`VectorSource` | `test_geometry_and_geojson` | **已完成** |
| **Step 3** | `View`（多投影+2D/3D）、`Map`、图层基类、`LayerListModel` | `test_view_map_and_layer_model` | **已完成** |
| **Step 4** | `XYZTileSource`、`OfflineDirectoryTileSource`、`MBTilesTileSource`、离线网格 | `test_tile_and_offline_sources` | **已完成** |
| **Step 5** | `TileReprojector`、`ReprojectedTileCache`、`TileLayer` 透明重投影 | `test_tile_reprojection` | **已完成** |
| **Step 6** | `MvtFormat`、`VectorTileSource`、`VectorTileLayer` + 矢量资产 | `test_vector_tile` | **已完成** |
| **Step 7** | 多源地形、`TerrainMeshBuilder`（法线+裙边）+ 示例 DEM | `test_terrain` | **已完成** |
| **Step 8** | Assimp+OBJ 模型加载、`Model3DLayer`、`RayPicker` + 示例模型 | `test_model_loader_and_picker` | **已完成** |
| **Step 9** | `MapCamera`、OpenGL 渲染器、`MapWidget`（属性/槽/信号/HUD） | `test_camera_and_map_widget` | **已完成** |
| **Step 10** | Demo 应用、`README`、**Qt 5.15 + Qt 6 双版本全量验证** | 全量 CTest + `test_functional_verification` + Demo | **已完成** |

### 构建与测试命令

```bash
# Qt 6
cmake -S . -B build-qt6 -G Ninja -DMLQT_QT_VERSION=6 \
  -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/qtbase;/opt/homebrew/opt/qttools"
cmake --build build-qt6
ctest --test-dir build-qt6 --output-on-failure

# Qt 5.15
cmake -S . -B build-qt5 -G Ninja -DMLQT_QT_VERSION=5 \
  -DCMAKE_PREFIX_PATH="/opt/homebrew/opt/qt@5"
cmake --build build-qt5
ctest --test-dir build-qt5 --output-on-failure
```

---

## 六、已确认决策摘要

| 议题 | 决策 |
| :--- | :--- |
| Qt 绑定形态 | **仅 Widgets**（`QOpenGLWidget` + `Q_PROPERTY` + `QAbstractListModel`），不做 QML |
| 三维形态 | **Web Mercator 3D 透视地形**（非球面 Globe） |
| 在线底图 | 可配置 XYZ；无网自动降级内置离线网格 |
| 补充能力 | 矢量瓦片（MVT）、已加载底图重投影、离线目录/MBTiles |
| Qt 下限 | **5.15+** |
| 质量门禁 | 每功能配套 QtTest，双版本最终全量验证 |

---

*本文档随实施进度更新「状态」列；详细接口以实现代码与单元测试为准。*
