# MapLiteQt 接入 3D Tiles 服务可行性评估

> 评估对象：OGC 3D Tiles 1.0 / 1.1 服务（`tileset.json` + `b3dm`/`i3dm`/`pnts`/`cmpt`/glTF，支持在线 HTTP 与本地离线目录）  
> 评估基线：当前仓库 `fix/tile-retry-backoff` 分支代码（Qt 5.15 / Qt 6.x + OpenGL 3.3 Core，无 QML）  
> 结论日期：2026-12-23

---

## 一、结论摘要

**总体结论：技术可行，但属于中等偏大的新增子系统，不是简单增加一个瓦片源。**

当前工程已经具备可复用的基础：Qt Widgets + OpenGL 3.3 Core 渲染管线、2D 倾斜/3D 球面视图、RTE 大坐标防抖思想、异步网络与 MBTiles 磁盘缓存模式、图层框架、QtTest 双版本验证体系。但 3D Tiles 与现有 XYZ 栅格/矢量瓦片在数据模型、LOD 机制、坐标系和材质要求上差异很大，需要新增：

1. **3D Tiles 数据解析层**：`tileset.json` 树、包围体、变换、外部 tileset、b3dm/i3dm/pnts/cmpt 容器、glTF 2.0/GLB；
2. **3D Tiles 调度层**：基于几何误差/屏幕空间误差的 LOD 遍历、请求优先级、异步解析、缓存与淘汰；
3. **3D Tiles 渲染层**：ECEF/WGS84 到当前渲染坐标系的转换、RTE、glTF 材质/纹理/透明、实例化、点云、拾取；
4. **3D 球面路径补强**：当前 `Mode3D` 只走 `drawGlobe3D`，模型渲染、拾取、球面相机射线等尚未接入，且地球是单位球而非 WGS84 椭球。

**推荐路线：**

| 场景 | 建议方案 | 风险 | 预估周期（1 名熟悉 C++/OpenGL/GIS 的开发者） |
| :--- | :--- | :--- | :--- |
| 单站点/小范围（园区、单体 BIM、单块倾斜摄影） | **方案 A：局部 ENU 模式**，把 3D Tiles 转换到局部切平面，复用现有 2D 倾斜 3D 场景与 `MapCamera`/RTE | 低 | PoC 4–6 人日；MVP 约 2–3 周 |
| 城市级/全球在线服务（Cesium ion、Google Photorealistic 等） | **方案 B：球面 3D 模式**，补强 `GlobeCamera` + RTE + 椭球/经纬度转换 + 3D Tiles 渲染器 | 中高 | PoC 约 1 周；生产级 1.0 子集约 1.5–3 个月 |

**建议先做 1 周 PoC**：加载一个本地 `tileset.json`（含 b3dm/glb 建筑或倾斜摄影样例），在已知经纬度与底图对齐，验证坐标转换、RTE 精度、材质渲染和性能，再决定走方案 A 还是方案 B。

---

## 二、需求范围与假设

### 2.1 本次评估覆盖

- 3D Tiles 1.0：`tileset.json`、`b3dm`、`i3dm`、`pnts`、`cmpt`、外部 tileset、glTF 2.0（`.glb`/`.gltf` 及外部资源）；
- 3D Tiles 1.1：tile 直接引用 glTF、多 content、显式 tileset 树；隐式瓦片（implicit tiling）、metadata、styling 列为后续可选；
- 在线服务：自定义 HTTP(S) URL、Cesium ion 风格 endpoint/token、本地文件/目录离线加载；
- 渲染：建筑白模/精模、倾斜摄影、点云、实例化模型；拾取与图层显隐/透明度；
- 约束：保持 Qt 5.15 / Qt 6.x 兼容、Qt Widgets、无 QML、不引入必须的重型依赖；沿用 CMake 可选依赖策略。

### 2.2 不在本次评估内

- 3D Tiles 数据生产（OSGB/倾斜摄影转 3D Tiles、BIM 导出、服务端发布）；
- 3D Tiles 样式语言（`tileset.json` styling）、metadata 业务属性查询（可后续扩展）；
- 动画、蒙皮、Morph Target、阴影、环境光遮蔽、PBR 完整光照模型；
- 球面地形与 3D Tiles 的精确互操作（如地下剖切、碰撞检测、量测）。

---

## 三、现有能力盘点（代码依据）

| 能力 | 现状 | 代码位置 | 对 3D Tiles 的支撑度 |
| :--- | :--- | :--- | :--- |
| 渲染框架 | `QOpenGLWidget` + OpenGL 3.3 Core，GLSL 330，24 位深度 | `demo/main.cpp:10-16`、`src/qt/MapWidget.cpp:85-90`、`src/render/MapRenderer.cpp:27-271` | 可复用；需新增 3D Tiles 着色器与渲染器 |
| 2D / 倾斜 3D | `drawTiles2D` + `VectorGlRenderer` + `drawModels`，Web Mercator 局部 RTE | `src/render/MapRenderer.cpp:3017-3042`、`src/render/MapCamera.cpp:10-52` | 可作为方案 A 的渲染底座 |
| 球面 3D | `drawGlobe3D`：单位球（半径 1）、经纬度直接映射球面、相机在函数内计算、无 RTE | `src/render/MapRenderer.cpp:1422-1484`、`src/render/MapRenderer.cpp:1351` | 可显示底图/地形；接入 3D Tiles 需补强相机、RTE、椭球转换 |
| 3D 模式模型/地形 | `render()` 在 `Mode3D` 下只调用 `drawGlobe3D`，未调用 `drawModels` / `drawTerrain3D`；`drawTerrain3D` 目前无调用点 | `src/render/MapRenderer.cpp:3017-3042`、`src/render/MapRenderer.cpp:2829`、`src/render/MapRenderer.cpp:2940` | **缺口**：3D 球面路径尚无模型渲染与拾取 |
| 模型加载 | Assimp 6.0.5（可选）+ 纯 C++ OBJ；`ModelVertex` 仅 pos/normal/uv；`ModelMaterial` 有 `diffuseTexture` 字段但未加载、着色器也未采样纹理 | `CMakeLists.txt:48-76`、`src/source/ModelLoader.cpp:229-285`、`include/maplite/source/ModelAsset.h:13-17,40-46`、`src/render/MapRenderer.cpp:111-152` | **部分支撑**：glTF 解析可复用 Assimp，但材质/纹理/透明/顶点色/实例化需补齐 |
| 模型拾取 | `pickModel` 使用 2D Web Mercator 相机射线 + AABB；球面 3D 无射线拾取 | `src/render/MapRenderer.cpp:871-887`、`src/qt/MapWidget.cpp:1441-1490` | 需为球面/局部 3D 增加射线与包围体/网格拾取 |
| 坐标系 | Web Mercator + 4326/3395/UTM；WGS84 椭球常数仅在 `Projection.cpp` 匿名命名空间内用于 3395/UTM | `include/maplite/core/Projection.h:24`、`src/core/Projection.cpp:18-21` | 无 ECEF/大地坐标/ENU 公共 API，需新增 |
| 异步网络与缓存 | `XYZTileSource`：`QNetworkAccessManager` 并发 8、失败指数退避、内存 LRU、MBTiles 磁盘缓存；`OnlineTerrainSource`：异步队列 | `include/maplite/source/XYZTileSource.h:131-238`、`src/source/TerrainSource.cpp` | 网络/缓存模式可复用，但需面向任意 URL 的 tileset/content 请求与磁盘缓存 |
| 图层体系 | `BaseLayer` + `LayerType`（Tile/Vector/VectorTile/Terrain/Model3D/LayerGroup）；`MapWidget` 手工同步数据源到渲染器 | `include/maplite/core/Types.h:26-34`、`include/maplite/layer/BaseLayer.h`、`src/qt/MapWidget.cpp:1076-1084` | 可新增 `Tile3DLayer`，但渲染器目前不按图层栈遍历，需要显式同步 |
| 测试与构建 | QtTest + CTest，Qt 5/6 双构建；离屏 `QT_QPA_PLATFORM=offscreen` | `CMakeLists.txt:172-199`、`tests/` | 可新增纯 CPU 解析/调度测试；GPU 测试需谨慎处理无 GL 上下文环境 |

---

## 四、3D Tiles 需求与现有能力差距矩阵

| 3D Tiles 能力 | 规范要点 | 当前支持 | 缺口/工作量 |
| :--- | :--- | :--- | :--- |
| `tileset.json` | `asset.version`、`geometricError`、`root`、`children`、`boundingVolume`（box/sphere/region）、`transform`、`refine`（ADD/REPLACE）、`content`、1.1 `contents`/`implicitTiling` | 无 | 新增 JSON 解析、树结构与校验（约 600–1000 行） |
| 外部 tileset | tile content 指向另一个 `tileset.json` | 无 | 递归加载与合并、循环引用防护 |
| b3dm | 28 字节头 + feature table/batch table + 内嵌 GLB；`BATCH_LENGTH`、`RTC_CENTER`、`CESIUM_RTC` | 无 | 解析头/JSON/binary 偏移，提取 GLB 与 RTC（约 300–500 行） |
| i3dm | 32 字节头 + 实例 feature table（`INSTANCES`、`RTC_CENTER`）+ GLB/URI | 无 | 解析实例变换，渲染用 `glDrawElementsInstanced` 或 CPU 展开（约 400–600 行） |
| pnts | 点云属性（POSITION/RGB/RGBA/NORMAL/CLASSIFICATION 等）、可选 Draco | 无 | 点云解析与点渲染着色器；大数据分块/流式（约 500–800 行） |
| cmpt | 多个 tile 内容组合 | 无 | 递归拆分即可（约 100 行） |
| glTF 2.0 / GLB | JSON+BIN chunk、节点变换、PBR 材质、纹理、alphaMode、doubleSided、顶点色、可选 Draco/KTX2/meshopt | Assimp 可解析基础网格；当前只取 pos/normal/uv/漫反射颜色 | 扩展 `ModelAsset`/加载器/着色器：纹理、透明、顶点色、双面、实例化；或内置轻量 glTF 解析器 |
| 坐标与变换 | ECEF（WGS84 椭球，米）+ 列主序 4×4 `transform` + glTF Y-up→Z-up + `RTC_CENTER` | 单位球 + 经纬度球面；模型有简单 Y-up 旋转 | **核心难点**：需 ECEF↔大地坐标/ENU 转换、双精度矩阵、RTE、椭球/球面取舍 |
| LOD 遍历 | 按 `geometricError`、包围体到相机距离、视口高度计算 SSE，决定细化/合并；父瓦片占位 | 2D XYZ 按层级/距离选瓦片 | 新增通用树遍历与 SSE 调度器（约 800–1500 行） |
| 异步加载/缓存 | 请求优先级、取消、并发限制、失败重试、磁盘缓存、GPU/CPU 内存预算、LRU 淘汰 | 有 XYZ 的成熟模式 | 复用模式，新增 tileset/content 缓存与线程池解析 |
| 材质渲染 | PBR（简化可用 Blinn-Phong）、纹理、透明混合/遮罩、双面、顶点色、雾/光照 | 仅纯色 Blinn-Phong，无纹理/透明/顶点色 | 扩展模型管线或新增 3D Tiles 着色器；透明排序 |
| 拾取/交互 | 射线拾取 tile/要素/点，属性查询 | 仅 2D 模型 AABB 拾取与球面天体拾取 | 球面/局部 3D 射线、包围体/网格/GPU ID 拾取 |
| 服务接入 | 任意 HTTP URL、Cesium ion endpoint/token、鉴权、重定向、离线目录 | 有 `{key}` 占位与在线地形模板 | 增加 endpoint 发现、请求头/token 注入、本地文件/目录 |

---

## 五、关键技术难点与方案分析

### 5.1 坐标系与椭球：最容易“看起来能加载但位置偏”的地方

3D Tiles 的顶点/包围体位于 **ECEF（WGS84 椭球，米）**，而当前 3D 球面是**半径 1 的单位球**，并且用大地纬度直接作为球面纬度：

```cpp
// src/render/MapRenderer.cpp:273-281, 1351
QVector3D spherePointFromLonLat(double lonDeg, double latDeg, double radius = 1.0) {
    const double lon = lonDeg * kPi / 180.0;
    const double lat = latDeg * kPi / 180.0;
    return QVector3D(radius * cos(lat) * cos(lon), radius * cos(lat) * sin(lon), radius * sin(lat));
}
```

如果把 ECEF 直接除以 `a = 6378137` 缩放到单位球，大地纬度 45° 的点会落到地心纬度约 44.8076°，与底图/地形的球面位置偏差约 **0.19°（约 21 km）**，不可接受。

**可行转换方案：**

| 方案 | 做法 | 优点 | 缺点 | 适用 |
| :--- | :--- | :--- | :--- | :--- |
| A1：ECEF→大地坐标→球面 | 每个顶点/包围体用双精度求 `(lon, lat, h)`，再映射为 `spherePointFromLonLat(lon, lat, 1 + h/a)` | 与现有球面底图/地形经纬度对齐；改动最小；局部形状视觉正确 | 椭球与球面径向尺度有约 0.1%–0.3% 差异；不适用于高精度量测；需逐顶点双精度转换或预转换 | 球面 3D 快速接入 |
| A2：升级地球为 WGS84 椭球 | 球面网格/地形/大气/相机全部按椭球半径计算，直接使用 ECEF/a + RTE | 与 3D Tiles 数学一致，精度最好，长期正确 | 影响现有 `drawGlobe3D`、地形置换、大气、底图贴图、相机高度与测试；工作量较大 | 生产级球面 3D |
| B：局部 ENU 模式 | 选锚点 `(lon0, lat0)`，把 ECEF 经 `transform` 转到锚点 ENU（东/北/天，米），再映射到现有 Web Mercator 局部 RTE 场景 | 复用现有 `MapCamera`、2D 倾斜地形、模型渲染/拾取；单站点实现快 | 范围大时曲率/投影变形明显；只适合局部场景；与球面模式需要不同的包围体/相机计算 | 单站点/园区 MVP |

**建议**：先确认业务范围。单站点优先走 **B** 快速交付；城市/全球服务走 **A1 过渡到 A2**。无论哪种，都必须在加载阶段用**双精度**完成 `tileset.transform × tile.transform × RTC × glTF node transform` 的组合，不能把 ECEF 大坐标直接塞进 `float` 顶点。

### 5.2 大坐标精度与 RTE

- 3D Tiles ECEF 坐标量级约 `6.3×10^6 m`，`float` 在 6378 km 处的分辨率约 0.5 m，无法满足高缩放级别（zoom 18+ 分辨率 < 1 m/px）的精度。
- 当前 `drawGlobe3D` 直接在 GPU 使用单位球绝对坐标，未做 RTE；在 zoom 22 时单位球 `float` 精度约 0.6 m，本身也会抖动。
- **方案**：每帧在 CPU 用 `double` 计算相机相对矩阵（`world - cameraOrigin`），将瓦片局部坐标（相对 RTC/瓦片中心）以 `float` 上传；或把 `View::center` 对应的球面点作为局部原点，逐瓦片计算 `double` 平移后转 `float` 矩阵。现有 2D 路径的 RTE 思路可复用，但球面路径需要重构相机与矩阵生成。

### 5.3 球面 3D 相机与拾取缺口

- 球面相机目前完全封装在 `drawGlobe3D` 内部（`src/render/MapRenderer.cpp:1430-1484`），外部只能拿到 `lastGlobeVP_`/`lastGlobeEye_`（且 `lastGlobeVP_` 是星空投影，不是地球投影）。
- `MapWidget` 在 3D 模式下仍用 `camera_.screenToGround()` / `camera_.screenToRay()` 处理点击和光标经纬度（`src/qt/MapWidget.cpp:1441-1490, 1560`），这些是 Web Mercator 2D 相机，在球面模式下并不对应真实球面位置。
- 3D Tiles 接入前建议先抽取 `GlobeCamera`（或扩展 `MapCamera`）：统一输出 view/projection/viewProjection、eye、相机高度、屏幕射线、球面交点，并供渲染、拾取、`MapWidget` 共用。该重构同时能修正现有球面模式的光标/点击行为。

### 5.4 深度精度与近远裁剪面

- 球面模式当前 `near = altitude * 0.12`，`far = altitude + 2.5`（单位球，`src/render/MapRenderer.cpp:1466-1473`）。高缩放时 `altitude` 可到 `1e-6`，`near/far` 比值可达 `2×10^7`，24 位深度缓冲精度不足，3D 建筑/倾斜摄影会出现深度冲突（z-fighting）和远处闪烁。
- 需要根据相机高度和场景范围动态收紧 `far`（例如高缩放时只覆盖附近瓦片），或采用对数深度/反向 Z；透明瓦片还需单独排序并关闭深度写入。

### 5.5 glTF 材质与渲染能力缺口

- 现有 `ModelVertex` 只有位置/法线/UV（`include/maplite/source/ModelAsset.h:13-17`），`ModelMaterial` 虽有 `QImage diffuseTexture` 但 `ModelLoader.cpp` 未填充，`kModelFS` 也未采样纹理（`src/render/MapRenderer.cpp:129-152`）。
- 3D Tiles 常见 glTF 特性：`pbrMetallicRoughness.baseColorFactor/baseColorTexture`、`alphaMode`（OPAQUE/MASK/BLEND）、`doubleSided`、顶点色、节点层级变换、多 primitive、内嵌/外部图片；以及 `KHR_draco_mesh_compression`、`KHR_texture_basisu`、`EXT_meshopt_compression` 等扩展。
- Assimp 6.0.5 可解析 glTF 2.0/GLB 基础网格，但：
  - 当前加载器只取顶点/法线/UV0/漫反射色，丢弃纹理、透明度、节点变换（`aiProcess_PreTransformVertices` 会压平）；
  - 每瓦片创建 `Assimp::Importer` 有开销，海量小瓦片需评估；
  - Draco/KTX2/meshopt 支持不确定，应按 `extensionsRequired` 显式检测并报错/跳过，不能静默渲染错误；
  - Assimp 是可选依赖（`CMakeLists.txt:50,65-70`），缺失时 3D Tiles 的 glTF 支持需降级或关闭。
- **建议**：扩展 `ModelAsset`/`ModelMaterial` 支持纹理、alphaMode、doubleSided、顶点色、节点变换；渲染增加纹理采样与透明混合。若希望保持“Assimp 可选”，可参考 `MvtFormat` 的零依赖思路实现轻量 GLB/glTF 解析器（Qt JSON + QImage），或提供 `MLQT_ENABLE_3DTILES` 特性开关要求 Assimp。

### 5.6 LOD 调度、缓存与性能

现有 XYZ 瓦片是规则四叉树，3D Tiles 是任意树（含 `ADD`/`REPLACE`、外部 tileset、隐式瓦片），需独立调度器：

- **SSE 计算**：`SSE = geometricError × viewportHeight / (2 × distance × tan(fovY/2))`（球面透视）；2D 正交可用 `geometricError / resolution`。超过阈值（如 16 px）则细化子节点；`REPLACE` 时父瓦片被替换，`ADD` 时父子叠加。
- **包围体**：`box`（中心 + 3 个半轴向量）、`sphere`、`region`（弧度经纬度 + 高度范围）都要能计算到相机的距离与视锥可见性；需处理 tile `transform` 对包围体的作用（`region` 在 EPSG:4979 下按规范处理）。
- **请求与缓存**：按屏幕误差/距离排序请求；父瓦片作为占位预览；取消离开视野的请求；并发限制；失败指数退避（可复用 `XYZTileSource` 的退避与 `OnlineTerrainSource` 的队列）；磁盘缓存按 URL 哈希或目录结构；CPU 解析放 `QThreadPool`，GPU 上传必须在 GL 线程（通过队列到 `paintGL`）。
- **内存预算**：CPU 几何/纹理与 GPU VAO/VBO/纹理分开计费，LRU 淘汰且不淘汰当前帧可见瓦片/父瓦片；支持按图层设置预算。
- **点云**：`pnts` 可能百万级点，需按块流式加载、点大小衰减、颜色/分类着色；当前只有星空点精灵，无通用点云管线。
- **实例化**：`i3dm` 优先用 `glDrawElementsInstanced`，避免 CPU 展开导致内存爆炸。
- **透明**：`BLEND` 材质需按相机距离排序，关闭深度写入但保留深度测试；与地形/球面深度共享。

### 5.7 服务接入与鉴权

- 自定义服务：`https://host/path/tileset.json`，content URI 相对 tileset 解析，支持 `%` 编码与查询参数。
- Cesium ion 风格：先用 token 请求 asset endpoint，拿到 `url` 与 `accessToken`，后续请求附加 `access_token`；Google Photorealistic 3D Tiles 使用 `key` 查询参数。实现上提供 `setUrl`、`setToken`/`setHeaders`、`setEndpointUrl` 即可，不要把 token 写死或打印到日志。
- 网络层需支持 HTTPS、重定向、超时、取消、重试与磁盘缓存；桌面 Qt 的 TLS 依赖平台/OpenSSL，需在部署文档说明。
- 本地离线：支持 `file://` 或目录路径加载 `tileset.json`，便于测试与离线演示。

---

## 六、建议架构与模块划分

```text
include/maplite/
├── core/
│   ├── Ecef.h/.cpp              # WGS84 椭球、ECEF↔大地坐标、ENU、双精度矩阵工具
│   └── Types.h                  # LayerType 增加 Tile3D
├── source/
│   ├── Tiles3D/
│   │   ├── Tileset.h/.cpp       # tileset.json 解析、TileNode、BoundingVolume、Transform
│   │   ├── TileContent.h/.cpp   # b3dm/i3dm/pnts/cmpt/glb 解析与结构
│   │   └── Tile3DSource.h/.cpp  # QObject：网络/本地、异步解析、缓存、重试、信号
├── layer/
│   └── BaseLayer.h              # Tile3DLayer : BaseLayer（source、opacity、zIndex、memoryBudget）
└── render/
    ├── GlobeCamera.h/.cpp       # 球面相机（view/proj/eye/射线/高度），供渲染与拾取共用
    ├── Tile3DRenderer.h/.cpp    # 遍历/SSE、GPU 缓存、实例化、点云、材质、RTE 矩阵
    └── MapRenderer.cpp          # Mode3D 中调用 Tile3DRenderer；2D 倾斜可选调用局部 ENU 模式
```

**与现有代码的衔接：**

1. `Tile3DSource` 复用 `QNetworkAccessManager` + `QThreadPool` + MBTiles/目录缓存思路，发 `tilesetLoaded`、`tileReady`、`tileFailed`、`loadProgress` 信号；
2. `Tile3DRenderer` 仿照 `VectorGlRenderer` 作为 `MapRenderer` 的成员，持有 GL 资源并在 `release()` 清理；
3. `MapWidget` 增加 `load3DTiles(url)`、`clear3DTiles()`、`set3DTilesVisible/Opacity`，`syncRendererSources()` 同步图层；
4. `LayerListModel` 支持 `LayerType::Tile3D` 显示名；
5. 球面相机抽取后，`MapWidget` 的 3D 点击/光标/模型拾取改用球面射线；
6. Demo 增加“加载 3D Tiles（本地/URL）”入口，默认用 `assets/tiles3d/` 下的离线测试 tileset。

---

## 七、分阶段路线与工作量估算

> 估算前提：1 名熟悉 C++/Qt/OpenGL/GIS 的开发者，熟悉本仓库；不含数据生产、服务端部署与美术资源制作。

| 阶段 | 范围 | 交付物 | 估算 |
| :--- | :--- | :--- | :--- |
| **Phase 0：PoC** | 选定 A（局部 ENU）或 B（球面）；解析最小 `tileset.json` + b3dm/glb；双精度变换 + RTE；固定 LOD 或简单 SSE；渲染纯色/纹理模型；与底图对齐验证 | PoC 程序/测试 + 对齐截图 + 精度/帧率记录 | **4–7 人日**（方案 A 4–6，方案 B 约 1 周） |
| **Phase 1：MVP** | tileset 树遍历 + SSE LOD（REPLACE 优先）；异步 HTTP/本地加载 + 磁盘缓存 + 重试；b3dm/glb；基础材质（baseColor/纹理/alpha）；`Tile3DLayer` + `MapWidget` API；简单拾取；离线 fixture 与 QtTest | 可加载本地/在线 1.0 tileset 的建筑/倾斜摄影图层；Demo 入口 | **10–18 人日**（约 2–4 周） |
| **Phase 2：生产可用** | i3dm 实例化、pnts 点云、cmpt、外部 tileset；完整 glTF 材质（透明/双面/顶点色/多 primitive）、纹理与外部资源；椭球精确转换或球面升级；深度精度/透明排序；缓存淘汰与内存预算；球面拾取/属性；性能调优；Qt5/6 全量测试 | 生产级 3D Tiles 1.0 常用子集 | **20–30 人日**（约 1–1.5 个月） |
| **Phase 3：扩展（可选）** | 3D Tiles 1.1 隐式瓦片（subtree）、metadata/styling；Draco/KTX2/meshopt；Cesium ion endpoint/UI；点云 LOD 优化；阴影/量测等 | 按需排期 | **4–8 周+** |

**合计：** 方案 A 的 MVP 约 **2–3 周**；球面生产级 1.0 子集约 **1.5–3 个月**；完整 1.1 + 扩展约 **3 个月+**。

---

## 八、风险清单与缓解措施

| 风险 | 可能性 | 影响 | 缓解措施 |
| :--- | :--- | :--- | :--- |
| 椭球/球面坐标不一致导致整体偏移 | 高 | 高 | PoC 阶段用已知控制点校验；先实现 ECEF↔大地坐标↔球面/ENU 并写单元测试；明确 A/B 路线 |
| 大坐标 float 抖动、深度冲突 | 高 | 中高 | CPU 双精度 RTE 矩阵；收紧近远裁剪面/对数深度；zoom 18+ 截图对比 |
| glTF 材质/纹理/透明/实例化支持不足 | 高 | 中 | 扩展 `ModelAsset`/着色器；先支持 baseColor+纹理+alpha，复杂 PBR 简化；检测 `extensionsRequired` 并告警 |
| 球面 3D 路径缺少模型渲染/拾取/相机接口 | 高 | 中 | 先抽取 `GlobeCamera` 并接入 `MapWidget` 射线；3D Tiles 渲染与拾取共用 |
| LOD 遍历/缓存/并发复杂，易卡顿或内存膨胀 | 中 | 高 | 独立模块 + 单元测试；预算与 LRU；异步解析；父瓦片占位；限制并发与每帧上传量 |
| Assimp 可选/性能/扩展不支持 | 中 | 中 | 特性开关；轻量内置 glTF 解析或缓存 importer；Draco/KTX2/meshopt 可选依赖 |
| 在线服务鉴权/网络差异（Cesium ion/Google/私有服务） | 中 | 中 | 通用 URL + 可配置 token/headers/endpoint；重试退避；本地缓存；错误信号可诊断 |
| 透明/点云排序与深度交互 | 中 | 中 | 不透明/遮罩/混合分通道；透明关闭深度写入并排序；点云独立深度策略 |
| Qt 5.15/6 与 macOS OpenGL 3.3 约束 | 中 | 低中 | 沿用现有 GLSL 330 与 QtCompat；避免 `QPainter` 混入 `paintGL`；双版本 CTest |
| 依赖与仓库体积增加 | 低 | 低 | 默认零新增必选依赖；测试 fixture 生成小体积 glb/b3dm，不提交大资产 |

---

## 九、验收指标建议

**功能与正确性：**

- 本地 `tileset.json`（含 b3dm/glb）在指定经纬度加载，与底图/地形对齐误差在参考缩放下 ≤ 2 px；
- 支持 `box`/`sphere`/`region` 包围体、tile `transform`、`RTC_CENTER`/`CESIUM_RTC`、`ADD`/`REPLACE`；
- 缩放/旋转/倾斜时 LOD 平滑切换，无闪烁、无 z-fighting（zoom 18–22 检查）；
- 纹理/alpha/双面/顶点色正确；`extensionsRequired` 不支持时给出明确错误而非崩溃；
- 点击可拾取瓦片/要素（返回 tile/feature 标识），3D 球面模式下光标经纬度正确；
- 非法/截断/超大文件安全失败，不崩溃、不泄漏 GL 资源。

**性能与稳定性：**

- 典型城市场景（约 100–300 可见瓦片、百万级三角形）在 1280×800 下 ≥ 30 FPS（目标硬件实测），加载期间 UI 不阻塞；
- 内存/显存受预算约束，离开视野瓦片按 LRU 回收；取消请求后不再占用连接；
- 断网/超时后按退避重试，不永久占位；磁盘缓存重启后可复用。

**工程约束：**

- Qt 5.15 与 Qt 6 双版本编译、全量 CTest 通过；
- 新增测试覆盖：ECEF/ENU 往返、tileset 解析、b3dm/i3dm/pnts/cmpt 解析、SSE/包围体距离、URL 解析、缓存/重试、拾取；
- 不引入必须的重型依赖；Assimp/Draco/KTX2 保持可选并可通过 CMake 关闭。

---

## 十、备选方案对比

| 方案 | 说明 | 结论 |
| :--- | :--- | :--- |
| 自研 3D Tiles 子系统（本评估） | 新增解析/调度/渲染模块，复用现有 Qt/OpenGL/网络/图层基础 | **推荐**：符合纯原生 Qt、可控、可逐步交付 |
| QWebEngine + CesiumJS | 内嵌浏览器加载 Cesium，3D Tiles 能力最完整 | 不推荐：违背纯 C++/Qt Widgets 约束（`docs/TECHNICAL_DESIGN.md` 1.3 已否决），体积/内存开销大 |
| 离线转 glTF/OBJ 后用现有 `Model3DLayer` | 把 3D Tiles 转成单个/少量模型加载 | 仅适合极小静态场景；丢失 LOD/流式/实例化/点云，不是服务方案 |
| 引入 Cesium Native / osgEarth 等 C++ 引擎 | 直接获得 3D Tiles 能力 | 依赖与构建复杂度高，与项目“轻量、可选依赖”定位冲突 |

---

## 十一、决策建议

1. **先明确目标数据与服务形态**：单站点还是城市/全球；建筑/倾斜摄影/点云/BIM；在线（Cesium ion/私有服务）还是离线目录；是否必须 3D Tiles 1.1/隐式瓦片/Draco/KTX2。
2. **建议立即启动 1 周 PoC**：优先选一个真实小 tileset（或本地生成的 b3dm+glb fixture），验证：
   - ECEF→当前渲染坐标的转换与底图对齐；
   - RTE 与深度精度（zoom 18+）；
   - 纹理/透明材质与性能；
   - 球面拾取与相机接口是否满足交互。
3. **根据 PoC 结果定路线**：
   - 单站点业务 → 方案 A（局部 ENU），2–3 周可交付 MVP；
   - 城市/全球服务 → 方案 B（球面 3D），先抽取 `GlobeCamera` + RTE + ECEF/大地坐标，再迭代 3D Tiles 1.0 子集，1.5–3 个月达到生产可用。

**一句话结论：MapLiteQt 加载 3D Tiles 服务在架构与技术上可行，现有 OpenGL/网络/图层/测试基础可复用；主要成本集中在 ECEF/椭球坐标、球面 3D 相机与 RTE、glTF 材质渲染以及 3D Tiles LOD 调度四个子系统，建议以“局部 ENU PoC → 球面 3D 生产化”的两步走控制风险。**
