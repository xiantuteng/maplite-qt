# MapLiteQt 3D Tiles 实现技术方案

> 配套评估文档：[3DTILES_FEASIBILITY.md](3DTILES_FEASIBILITY.md)  
> 目标：在保持 Qt 5.15 / Qt 6.x、Qt Widgets、OpenGL 3.3 Core、无 QML、无强制新增重型依赖的前提下，支持加载本地与在线 3D Tiles 服务（OGC 3D Tiles 1.0 常用子集，预留 1.1 扩展）。  
> 基线分支：`fix/tile-retry-backoff`（2026-12-23）

---

## 一、目标、范围与分期

### 1.1 目标

1. 支持 `tileset.json`（显式树、`box`/`sphere`/`region` 包围体、tile `transform`、`refine` ADD/REPLACE、外部 tileset）；
2. 支持 3D Tiles 1.0 内容：`b3dm`、`i3dm`、`pnts`、`cmpt`，以及 3D Tiles 1.1 直接 glTF 内容（`.glb`/`.gltf`）；
3. 支持本地文件/目录与在线 HTTP(S)（自定义 URL、token/header、Cesium ion 风格 endpoint）；
4. 支持基于几何误差的 LOD 遍历、异步解析、磁盘/内存缓存、失败退避重试；
5. 支持基础材质（baseColor、纹理、alpha mask/blend、双面、顶点色、实例化、点云）；
6. 支持图层显隐/透明度/层级、3D 拾取、Demo 与 QtTest 双版本验证。

### 1.2 分期策略

| 阶段 | 渲染模式 | 内容范围 | 目的 |
| :--- | :--- | :--- | :--- |
| **Phase 1（MVP）** | **局部 ENU 模式**：复用现有 2D 倾斜 3D 场景（`MapCamera` + RTE + 地形深度） | `tileset.json`、`b3dm`、`cmpt`、GLB/glTF 基础材质；本地 + HTTP；显式 tileset | 快速交付单站点/园区/单块倾斜摄影场景，验证核心解析/调度/渲染 |
| **Phase 2（生产）** | **球面 3D 模式**：抽取 `GlobeCamera`，升级 WGS84 椭球 + RTE | `i3dm`、`pnts`、外部 tileset、完整材质、球面拾取、深度精度、性能与缓存预算 | 城市级/全球在线 3D Tiles 服务 |
| **Phase 3（可选）** | 两种模式 | 3D Tiles 1.1 隐式瓦片、metadata/styling、Draco/KTX2/meshopt、Cesium ion UI | 按业务需要扩展 |

> **关键设计：核心解析、调度与数据结构只实现一套，统一以 ECEF（双精度）为规范坐标系；"局部 ENU / 球面"只是渲染前的一个 `Placement` 矩阵策略。**

### 1.3 非目标（本期不做）

- 3D Tiles 数据生产/转换（OSGB→3D Tiles、BIM 导出、服务端发布）；
- 动画、蒙皮、Morph Target、完整 PBR/IBL、阴影、剖切、量测；
- 完整 1.1 metadata/styling 与隐式瓦片（Phase 3 视需求）；
- 把 3D Tiles 数据转换为现有 `Model3DLayer` 的离线方案（仅作为极小静态场景的备选，不纳入本方案）。

---

## 二、总体架构

```mermaid
flowchart TD
    subgraph Qt["Qt 绑定层"]
        MW["MapWidget\nload3DTiles / clear3DTiles / signals"]
        LM["LayerListModel"]
    end

    subgraph Core["核心与图层"]
        MAP["Map / View"]
        L3D["layer::Tile3DLayer\nvisible/opacity/zIndex/placement"]
        ECEF["core::Ecef + Mat4d\nWGS84/ECEF/ENU/双精度矩阵"]
    end

    subgraph Source["3D Tiles 数据层 (source)"]
        TS["Tile3DSource\nQNetworkAccessManager + QThreadPool + 磁盘缓存"]
        TP["TilesetParser\nJSON / 包围体 / transform / 外部 tileset"]
        CP["TileContentParser\nb3dm/i3dm/pnts/cmpt"]
        GL["GltfLoader\nGLB/glTF 2.0"]
    end

    subgraph Render["渲染层 (render)"]
        TR["Tile3DRenderer\n遍历/SSE + GPU缓存 + 材质/点云/实例化"]
        MR["MapRenderer\ndrawTiles2D / drawGlobe3D"]
        GC["GlobeCamera (Phase 2)\n球面相机/RTE/射线"]
    end

    MW --> L3D
    L3D --> TS
    TS --> TP --> CP --> GL
    TS -- "tileContentReady" --> MW
    MW -- "enqueue / sync" --> MR
    MR --> TR
    TR --> ECEF
    TR --> GC
    MAP --> MW
```

### 2.1 模块职责

| 模块 | 职责 | 依赖 |
| :--- | :--- | :--- |
| `core/Ecef.h/.cpp`、`core/Mat4d.h` | WGS84 椭球常数、ECEF↔大地坐标、ENU 基向量、双精度 4×4 矩阵 | 仅 QtMath/标准库 |
| `source/Tiles3D/Tileset.h/.cpp` | `tileset.json` 解析、`Tile3DNode` 树、包围体、累计变换、外部 tileset 引用 | Qt JSON、`Ecef` |
| `source/Tiles3D/TileContent.h/.cpp` | b3dm/i3dm/pnts/cmpt 容器解析、GLB 定位、RTC/实例/点云数据 | zlib（已有）、Qt Core |
| `source/Tiles3D/GltfLoader.h/.cpp` | glTF 2.0 / GLB 基础解析：节点变换、图元、材质、纹理、顶点色 | Qt JSON/Gui/QBuffer |
| `source/Tiles3D/Tile3DSource.h/.cpp` | 网络/本地加载、请求队列、优先级、重试、磁盘/内存缓存、线程池解析、信号 | Qt Network、QThreadPool |
| `source/Tiles3D/Tile3DTraversal.h/.cpp` | 纯 CPU 可见性/LOD/SSE 遍历，输出渲染列表与请求列表（可单测） | `Tileset`、`Ecef` |
| `render/Tile3DRenderer.h/.cpp` | GPU 资源缓存与上传、着色器、RTE 矩阵、不透明/透明通道、点云、实例化 | `QOpenGLFunctions_3_3_Core` |
| `render/GlobeCamera.h/.cpp`（Phase 2） | 球面相机 view/projection/eye/高度/屏幕射线，供 `drawGlobe3D`、拾取、`MapWidget` 共用 | `View`、`Ecef` |
| `layer::Tile3DLayer` | 图层属性、数据源、放置模式、预算/参数、变更信号 | `BaseLayer`、`Tile3DSource` |
| `MapWidget` | 对外加载 API、信号、同步渲染器、拾取分发、Demo 入口 | 现有框架 |
| `MapRenderer` | 持有 `Tile3DRenderer`，在 2D/3D 渲染路径中调用 | 现有渲染器 |

### 2.2 关键设计决策

1. **规范坐标统一为双精度 ECEF**：解析、变换合成、包围体全部在 `double` 下完成；只在最终送入 GPU 前转为 `float` 的相机相对矩阵与瓦片局部坐标。
2. **`Placement` 策略隔离模式差异**：`LocalEnu` 与 `Globe` 都只提供"ECEF → 渲染场景"的双精度变换；遍历、渲染、拾取共用同一套瓦片数据。
3. **独立 `Tile3DContent`，不复用 `ModelAsset`**：3D Tiles 需要纹理、alphaMode、doubleSided、顶点色、实例化、点云；避免污染现有 `Model3DLayer` 公共结构。
4. **内置轻量 glTF/GLB 解析器**：保证 Assimp 缺失时仍可加载 3D Tiles，符合项目"零强制新增依赖"策略；Assimp 继续服务于 `Model3DLayer`。
5. **异步解析 + GL 线程上传分离**：网络/磁盘/解析在 `QThreadPool`，GPU 资源创建与绘制只在 `paintGL` 内进行。
6. **先局部 ENU、后球面**：Phase 1 复用 `MapCamera`/2D 倾斜地形/RTE，最快形成可用闭环；Phase 2 再把同一套数据接入球面 3D。

---

## 三、坐标系统与大坐标精度方案

### 3.1 `core/Ecef`：WGS84 / ECEF / ENU

```cpp
// include/maplite/core/Ecef.h
namespace maplite { namespace proj {

constexpr double kWgs84A = 6378137.0;
constexpr double kWgs84F = 1.0 / 298.257223563;
constexpr double kWgs84E2 = kWgs84F * (2.0 - kWgs84F);

struct Vec3d { double x = 0, y = 0, z = 0; };

Vec3d ecefFromGeodetic(double lonDeg, double latDeg, double heightM = 0.0);
void  geodeticFromEcef(const Vec3d& ecef, double& lonDeg, double& latDeg, double& heightM);
void  enuBasis(double lonDeg, double latDeg, Vec3d& east, Vec3d& north, Vec3d& up);
Vec3d ecefToEnu(const Vec3d& ecef, const Vec3d& anchorEcef,
                const Vec3d& east, const Vec3d& north, const Vec3d& up);
Vec3d enuToEcef(const Vec3d& enu, const Vec3d& anchorEcef,
                const Vec3d& east, const Vec3d& north, const Vec3d& up);
/** 椭球面点（米，未缩放） */
Vec3d ellipsoidPoint(double lonDeg, double latDeg, double heightM = 0.0);

}}
```

- `geodeticFromEcef` 用 Bowring 初值 + 2~3 次迭代，精度优于 1e-6 m；
- 单元测试覆盖：`geodeticFromEcef(ecefFromGeodetic(lon,lat,h))` 往返误差 < 1e-6 m；
- 现有 `src/core/Projection.cpp:18-21` 的 WGS84 常数可改为引用此处，避免重复。

### 3.2 `Mat4d`：双精度矩阵

```cpp
// include/maplite/core/Mat4d.h
struct Mat4d {
    double m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}; // 列主序，与 glTF/3D Tiles 一致
    static Mat4d identity();
    static Mat4d translate(double x, double y, double z);
    static Mat4d scale(double x, double y, double z);
    static Mat4d fromColumnMajor(const double* data);
    static Mat4d fromRotationTranslation(const double r[9], const Vec3d& t);
    Mat4d operator*(const Mat4d& o) const;
    Vec3d transformPoint(const Vec3d& p) const;
    Vec3d transformVector(const Vec3d& v) const;
    Mat4d inverse() const; // 通用 4x4 求逆，用于拾取
    void toFloat(QMatrix4x4& out) const;
};
```

### 3.3 3D Tiles 变换合成（加载阶段）

每个 tile 的累计世界矩阵：

```text
worldEcef = rootTransform × tile.transform(自身) × ... × parentTransform
```

对 glTF 内容，顶点依次经过：

```text
v_ecef = worldEcef × T(RTC_CENTER / CESIUM_RTC) × gltfNodeWorld × v_gltf
```

- glTF 为 Y-up，3D Tiles 规范要求转到 Z-up（`rotateX(+90°)` 或按规范实现，需用样例验证符号）；**不要**沿用 `Model3DLayer` 的 `-90°` 旋转，需独立实现并用测试锁定。
- `RTC_CENTER`（b3dm/i3dm feature table）与 `CESIUM_RTC`（glTF 扩展 `CESIUM_RTC.center`）等价，均作为内容到 tile 的平移。
- 为避免大坐标进入 `float`：解析后**顶点保留在"瓦片局部/内容局部"坐标系**（相对 `tileOrigin = worldEcef × contentToTile` 的平移部分），`float` 即可精确表达；完整 `double` 世界矩阵保留在 CPU，绘制时按 3.4/3.5 计算相机相对矩阵。

### 3.4 Phase 1：局部 ENU 放置（`PlacementMode::LocalEnu`）

适用：单站点/小范围；视图投影限制为 `EPSG:3857`（Web Mercator）；渲染在现有 2D 模式（`pitch > 0` 即倾斜 3D，地形/模型路径已存在）。

**锚点与变换：**

```text
anchor = (lon0, lat0, anchorHeightM)
O = ecefFromGeodetic(lon0, lat0, 0)
(east, north, up) = enuBasis(lon0, lat0)
metricScale = 1 / cos(lat0)           // Web Mercator 局部比例：1 真实米 = 1/cos 墨卡托米
sceneScale  = metricScale             // x/y/z 同比例，保证 3D 模型不变形

P_sceneRelAnchor = sceneScale * R_enu^T * (P_ecef - O)
                 // = (east, north, up) * sceneScale
```

锚点在场景中的位置：

```text
anchorMercator = proj::fromLonLat(lon0, lat0)
anchorZ        = anchorHeightScene   // 若叠加地形：sampleTerrain(lon0,lat0)*verticalExaggeration/cos(lat0)
```

**渲染 RTE 矩阵（每瓦片、每帧）：**

```text
// placement 把 ECEF 映射到"相对锚点的场景坐标"
tileToAnchor = sceneScale * R_enu^T * (worldEcef - O)   // double 4x4
tileOriginAnchor = tileToAnchor * (0,0,0)               // 瓦片局部原点在锚点场景系的位置
viewOriginScene  = (view.center().x, view.center().y, 0) // MapCamera 的 RTE 原点

// 相对视图中心（双精度）
tileOriginRelView = anchorMercator - viewOriginScene + tileOriginAnchor
                  + (0, 0, anchorZ)

// 旋转/缩放部分转 float，平移部分用双精度相减后再转 float
QMatrix4x4 model;
model.setToIdentity();
// R = sceneScale * R_enu^T * rotation(worldEcef)，以 float 写入 model 的 3x3
// translation = tileOriginRelView（double → float）
QMatrix4x4 mvp = camera.viewProjection() * model;
```

- 顶点以 `tileOrigin` 为原点，`float` 精度在单瓦片尺度（通常几百米）内足够；
- 高缩放时 `tileOriginRelView` 很小，避免 `6.3e6 m` 大数进入 `float`；
- 地形高程与 3D Tiles 的竖直对齐：
  - `anchorHeightM` 默认取锚点处地形采样值（无地形则 0，或由调用方指定）；
  - 3D Tiles 自身高度按真实米 × `sceneScale`，**不叠加地形 `verticalExaggeration`**；建议加载 3D Tiles 时把地形 `verticalExaggeration` 设为 1，或在 UI 中提示；
  - 若 3D Tiles 地面与地形有轻微 z-fighting，渲染时启用 `glPolygonOffset`（factor=1, units=1）或给图层提供 `heightOffset`。

**锚点自动确定：** 解析 `tileset.json` 后取 `root.boundingVolume` 的中心（box 中心 / sphere 中心 / region 中心）转大地坐标作为默认锚点；`MapWidget::load3DTiles` 允许显式传入 `anchorLon/anchorLat`。

### 3.5 Phase 2：球面 3D 放置（`PlacementMode::Globe`）

1. **抽取 `GlobeCamera`**：把 `MapRenderer::drawGlobe3D` 中的相机计算（`src/render/MapRenderer.cpp:1430-1484`）迁出为独立类，提供 view/projection/viewProjection/eye/altitude/屏幕射线，并供 `MapWidget` 3D 交互与拾取共用。
2. **升级地球为 WGS84 椭球**（推荐 A2）：
   - 将 `buildGlobeTileMesh` 的 `spherePointFromLonLat` 替换为 `ellipsoidPoint(lon, lat, h)`，统一除以 `kWgs84A` 缩放到近单位椭球；
   - 相机 `up` 使用大地法线，`east/north` 使用 ENU 基；
   - 地形置换、极冠、大气、底图贴图同步适配；补充回归测试。
3. **球面 RTE**：`GlobeCamera` 以相机/中心表面点为局部原点，CPU 双精度计算 `viewProjection`；地球瓦片与 3D Tiles 共用相机相对矩阵；球面 `near/far` 按相机高度动态收紧（高缩放时 `far` 只需覆盖附近瓦片），避免 24 位深度冲突。
4. **3D Tiles 放置矩阵**：`placement = scale(1/a)`；`tileToScene = placement * worldEcef`；每瓦片 `model = T(tileOrigin_scene - cameraOrigin_scene) * R`，全部 `double` 合成后转 `float`。
5. **快速过渡 A1（可选）**：若暂不升级椭球，可在顶点变换后把 ECEF 转大地坐标再映射到单位球 `spherePointFromLonLat(lon, lat, 1 + h/a)`；但法线/线性变换需额外处理，且椭球/球面有约 0.1%–0.3% 径向差异，**仅作 PoC，不作生产方案**。

### 3.6 包围体转换

- `box`：中心 `c` + 三个半轴向量 `hx/hy/hz`，先应用累计 `worldEcef`，再经 `placement` 转到场景；渲染/拾取用 OBB，视锥/距离可先用 8 个角点的 AABB 或直接 OBB 测试。
- `sphere`：中心/半径变换到场景（均匀缩放时半径乘 `sceneScale`）。
- `region`：按 EPSG:4979 解析 `[west,south,east,north,minH,maxH]`（弧度/米），按规范 region 不叠加 tile `transform`；在 ENU/球面下取四角+边界采样点转为 AABB/包围球用于视锥与距离。
- 遍历时缓存每个节点的场景包围体（锚点/放置变化时失效重算）。

---

## 四、数据模型与解析

### 4.1 `Tileset` / `Tile3DNode`

```cpp
// include/maplite/source/Tiles3D/Tileset.h
namespace maplite { namespace source {

struct BoundingVolume {
    enum class Kind { None, Box, Sphere, Region };
    Kind kind = Kind::None;
    double box[12] = {};       // center(3) + halfAxes(9), tile local
    double sphere[4] = {};     // center(3) + radius
    double region[6] = {};     // west,south,east,north (rad), minH,maxH (m)
};

struct TileContentRef {
    QString uri;               // 原始相对/绝对 URI
    QString resolvedUrl;       // 基于 tileset URL 解析后的绝对 URL/本地路径
    QString tileId;            // 所属 tile 稳定 id
};

struct Tile3DNode {
    QString id;                // 稳定 id（如 root/0/1 或 URI 哈希）
    int depth = 0;
    BoundingVolume boundingVolume;
    double geometricError = 0.0;
    bool refineAdd = false;    // false=REPLACE, true=ADD
    Mat4d localTransform;      // tile.transform（单位矩阵默认）
    Mat4d worldEcef;           // 累计：parent.worldEcef * localTransform
    QVector<std::shared_ptr<Tile3DNode>> children;
    std::shared_ptr<TileContentRef> content;   // 1.0 content / 1.1 contents[0]
    QVector<std::shared_ptr<TileContentRef>> contents; // 1.1 多 content
    bool contentIsExternalTileset = false;
    bool externalTilesetLoaded = false;
    // 运行时状态
    enum class LoadState { Empty, Requested, Loading, Ready, Failed };
    LoadState state = LoadState::Empty;
    QString lastError;
    // 场景包围体缓存（由 Placement 填充）
    mutable bool sceneBoundsValid = false;
    mutable Vec3d sceneBoundsMin, sceneBoundsMax;
    mutable Vec3d sceneCenter;
    mutable double sceneRadius = 0.0;
};

struct Tileset {
    QString version;           // "1.0" / "1.1"
    QString baseUrl;           // tileset.json 的绝对 URL/路径
    double geometricError = 0.0;
    std::shared_ptr<Tile3DNode> root;
    QStringList extensionsUsed;
    QStringList extensionsRequired;
    // 统计与元信息
    int nodeCount = 0;
    Extent rootExtentWgs84;    // 由根包围体估算，用于默认锚点/范围
};

}}
```

### 4.2 `tileset.json` 解析规则

- 用 `QJsonDocument::fromJson`，校验 `asset.version` 为 `1.0`/`1.1`；缺少 `root` 或解析失败返回明确错误；
- 支持 `content.uri` 与旧版 `content.url`，1.1 `contents[]`；URI 用 `QUrl::resolved` 相对 tileset 解析，本地路径转 `file://` 或保留规范路径；
- 内容 URI 以 `.json` 结尾（或内容类型为外部 tileset）标记 `contentIsExternalTileset`，遍历到该节点时按需加载并挂接子节点（防止循环引用：按 resolvedUrl 去重）；
- `transform` 为 16 个 double 列主序；未提供为单位矩阵；
- `refine` 默认 `REPLACE`（规范默认），`ADD` 时父子同时渲染；
- 1.1 `implicitTiling` 暂不支持：解析时记录并标记 `unsupported`，按 `tileFailed`/日志提示，不崩溃；
- `extensionsRequired` 中出现不支持的扩展时，该内容/瓦片加载失败并给出扩展名列表；`extensionsUsed` 不支持的只告警；
- 防递归过深/循环：最大深度（如 64）、URI 去重、节点数上限保护。

### 4.3 内容容器解析

#### b3dm

```text
28 字节头：magic "b3dm" | version(4) | byteLength(4) |
           ftJsonLen(4) | ftBinLen(4) | btJsonLen(4) | btBinLen(4)
数据区：   featureTable JSON | featureTable binary | batchTable JSON | batchTable binary | GLB
```

- 解析 feature table JSON：`BATCH_LENGTH`、`RTC_CENTER`（3 个 double）；`CESIUM_RTC` 在 glTF 扩展中补充；
- 记录 `batchTable` 供后续属性/拾取（Phase 2）；
- 校验 `byteLength` 与实际缓冲长度，截断/越界返回错误，不崩溃；
- GLB 载荷交给 `GltfLoader`，`contentToTile = T(RTC_CENTER) * gltfToTile`。

#### i3dm（Phase 2）

```text
32 字节头：magic "i3dm" | version | byteLength | ftJsonLen | ftBinLen |
           btJsonLen | btBinLen | gltfFormat(4: 0=URI, 1=embedded GLB)
feature table: INSTANCES, RTC_CENTER, POSITION/NORMAL/SCALE/ROTATION 等
```

- 解析每个实例的平移/旋转/缩放（或直接 4×4）为 `Mat4d`；
- 输出 `Tile3DContent::Kind::Instanced`，共享 glTF 网格 + 实例矩阵数组；渲染用 `glDrawElementsInstanced`，无实例化支持时按上限 CPU 展开；
- 量化实例（`QUANTIZED_VOLUME_*`）按规范反量化。

#### pnts（Phase 2）

```text
28 字节头：magic "pnts" | version | byteLength | ftJsonLen | ftBinLen |
           btJsonLen | btBinLen
feature table: POINTS_LENGTH, POSITION, RGB/RGBA, NORMAL, BATCH_ID 等
```

- 支持 `POSITION`、`POSITION_QUANTIZED`、`RGB`、`RGBA`、`RGB565`、`CONSTANT_COLOR`、`NORMAL`、`BATCH_ID`；
- 输出 `Tile3DContent::Kind::PointCloud`，顶点含位置/颜色/法线；大点云按块（如每块 ≤ 50 万点）上传；
- `POINTS_LENGTH` 上限保护（可配置，默认 500 万/瓦片），防止恶意/异常文件耗尽内存；
- Draco 压缩扩展为可选依赖：构建时检测到 Draco（`MLQT_ENABLE_DRACO`，默认 ON）则启用 `KHR_draco_mesh_compression` 解码，未检测到时保持明确错误。

#### cmpt

```text
16 字节头：magic "cmpt" | version | byteLength | tilesLength
数据区：   连续拼接的 tilesLength 个内嵌 tile（b3dm/i3dm/pnts/cmpt）
```

- 递归解析并合并为一个 `Tile3DContent`（多个 mesh 图元 / 实例 / 点云集合）；限制递归深度。

### 4.4 GLB / glTF 2.0 内置解析器（Phase 1 核心）

**支持范围：**

- GLB 头：12 字节（magic `glTF`、version=2、length）+ JSON chunk（0x4E4F534A）+ BIN chunk（0x004E4942）；
- `.gltf` 外部 JSON + `.bin` / 外部图片（相对 tile URI 解析，异步取回）；
- 节点层级：`matrix` 或 `translation/rotation/scale`（四元数）；`aiProcess_PreTransformVertices` 不适用，自行遍历节点；
- 网格图元：`POSITION`、`NORMAL`（缺失时按面生成平面法线）、`TEXCOORD_0`、`COLOR_0`（VEC3/VEC4，float/unsigned byte normalized）、索引（`UNSIGNED_SHORT`/`UNSIGNED_INT`，缺失时生成顺序索引）；
- 材质：`pbrMetallicRoughness.baseColorFactor`、`baseColorTexture`（含 `KHR_texture_transform` 可选）、`alphaMode`（OPAQUE/MASK/BLEND）、`alphaCutoff`、`doubleSided`、`emissiveFactor`（可简化为加色）、`KHR_materials_unlit`（可选）；
- 图片：`bufferView`（内嵌）、`data:` URI、外部 URI；使用 `QImage::loadFromData`（PNG/JPEG）；不支持的编码（KTX2 等）报错；
- 扩展：`CESIUM_RTC`；检测到 Draco 库时支持 `KHR_draco_mesh_compression`（`extensionsRequired` 中仍不支持的扩展如 Basisu/meshopt → 返回明确错误，不静默错误渲染；`extensionsUsed` 仅告警）。
- `asset.gltfUpAxis`：`Y`（默认）应用 `Rx(+90°)` 转到 Z-up，`Z` 保持不变；兼容旧版 `asset.version = "0.0"` 外部 tileset。

**输出数据结构：**

```cpp
enum class Tile3DAlphaMode { Opaque, Mask, Blend };

struct Tile3DVertex {
    float px = 0, py = 0, pz = 0;      // tile-local / RTC-local（米）
    float nx = 0, ny = 0, nz = 1;
    float u = 0, v = 0;
    uint8_t r = 255, g = 255, b = 255, a = 255;
};

struct Tile3DMaterial {
    QVector3D baseColorFactor{1, 1, 1};
    float alphaCutoff = 0.5f;
    Tile3DAlphaMode alphaMode = Tile3DAlphaMode::Opaque;
    bool doubleSided = false;
    bool unlit = false;
    bool hasTexture = false;
    QImage baseColorTexture;
};

struct Tile3DMeshPrimitive {
    std::vector<Tile3DVertex> vertices;
    std::vector<uint32_t> indices;
    Tile3DMaterial material;
    AABB bounds;
};

struct Tile3DPoint {
    float px = 0, py = 0, pz = 0;
    uint8_t r = 255, g = 255, b = 255, a = 255;
    int8_t nx = 0, ny = 0, nz = 127;
};

struct Tile3DContent {
    enum class Kind { Mesh, Instanced, PointCloud };
    Kind kind = Kind::Mesh;
    std::vector<Tile3DMeshPrimitive> primitives;      // 网格/实例共享网格
    std::vector<Mat4d> instanceTransforms;            // i3dm
    std::vector<Tile3DPoint> points;                  // pnts
    Mat4d contentToTile;                              // RTC / Y-up 修正后的内容→tile 变换
    QVector<int32_t> batchIds;                        // 可选：逐顶点 batch id（拾取/属性）
    QStringList unsupportedExtensions;
};
```

> 选型说明：内置解析器约 1000–1500 行，覆盖 3D Tiles 常见 GLB 内容；外部 `.gltf` 的复杂节点/动画不在范围内。若后续需要完整 glTF 特性，可在 `GltfLoader` 内部增加可选 Assimp 后端，而不改变上层接口。

---

## 五、LOD 遍历与异步加载

### 5.1 相机输入抽象

```cpp
struct Tile3DViewState {
    Vec3d eyeScene;            // 场景/ENU 坐标（双精度）
    QMatrix4x4 viewProjection; // 渲染用（相机相对）
    double viewportHeightPx = 1.0;
    double fovYDeg = 45.0;
    bool orthographic = false;
    double orthoResolutionMetersPerPx = 0.0; // 2D 正交时使用
    double maxScreenSpaceError = 16.0;       // 像素阈值
    int maxVisibleTiles = 512;
    int maxDepth = 32;
};
```

- **局部 ENU**：`eyeScene` 从 `MapCamera` 局部 RTE 相机反算并转到相对锚点场景坐标（见 3.4）；距离按 `* cos(lat0)` 还原为真实米；`geometricError` 单位米。
- **球面**（Phase 2）：`GlobeCamera` 提供 `eyeScene`（单位椭球场景）与 `altitudeMeters = altitude * a`；距离计算在 ECEF/椭球场景按 `* a` 还原为米。

### 5.2 SSE 与遍历算法

```text
distance = distancePointToBoundingVolume(eyeScene, node.sceneBounds)
SSE_px = node.geometricError * viewportHeightPx
         / (2 * max(distance, eps) * tan(fovY / 2))        // 透视
SSE_px = node.geometricError / orthoResolutionMetersPerPx // 正交
```

**遍历伪代码（DFS）：**

```cpp
void visit(node, refineParentActive):
    if node 为空/未加载外部 tileset:
        requestExternalTileset(node); return

    if !frustumIntersects(node.sceneBounds, view.viewProjection): return

    const bool hasChildren = !node.children.isEmpty();
    const double sse = computeSSE(node, view);
    const bool needsRefine = hasChildren && (node.depth < view.maxDepth)
                             && (sse > view.maxScreenSpaceError);

    if (!needsRefine || node.geometricError <= 0):
        // 叶子或达到阈值：选本节点
        selectNode(node);
        return

    // 需要细化：先请求/渲染子节点
    const bool parentSelected = node.refineAdd && parentVisible; // ADD 时父保留
    int selectedChildren = 0;
    for child in node.children:
        selectedChildren += visit(child, ...)

    if (selectedChildren == 0):
        // 子节点都不可用/被裁剪：回退父节点作为占位
        selectNode(node);
    else if (node.refineAdd && parentSelected):
        selectNode(node); // ADD：父子都画
    else:
        // REPLACE：父不画；但若子内容尚未就绪，可在渲染时用父内容占位
        if (!anyChildContentReady):
            selectNode(node, placeholder=true)

void selectNode(node, placeholder=false):
    if node.state == Ready && gpuContentAvailable:
        emit renderItem(node)
    else:
        requestContent(node, priority = sse 或距离)
        // 向上找最近已加载祖先作为占位（REPLACE 模式）
        if (placeholder && nearestReadyAncestor) emit renderItem(ancestor, placeholder)
```

**请求优先级：** 优先当前帧被选中但未加载的节点，按 `SSE` 降序 / 距离升序；父占位优先于子细节；同帧请求去重；已失败节点按退避时间冷却，不每帧重试。

**外部 tileset：** 节点内容为外部 `tileset.json` 时，加载并解析后把子节点挂到该节点下；递归触发遍历；用 `resolvedUrl` 集合防环。

### 5.3 `Tile3DSource`：加载、缓存与线程

**配置 API（草案）：**

```cpp
class Tile3DSource : public QObject {
    Q_OBJECT
public:
    explicit Tile3DSource(QObject* parent = nullptr);

    void setUrl(const QString& url);              // http(s):// 或 file://
    void setLocalPath(const QString& tilesetJsonPath);
    void setToken(const QString& token);          // 作为 Authorization / access_token
    void setHeaders(const QHash<QString, QString>& headers);
    void setEndpointUrl(const QString& endpoint); // Cesium ion 风格 endpoint（可选）
    void setDiskCacheEnabled(bool enabled);
    void setCacheDirectory(const QString& dir);
    void setMemoryBudgetMB(int mb);
    void setMaxConcurrentRequests(int n);         // 默认 8
    void setParseThreadCount(int n);              // 默认 2
    void setRetryBackoff(int initialMs, int maxMs); // 默认 500 / 30000
    void setMaxScreenSpaceError(double px);       // 默认 16
    void setMaxVisibleTiles(int n);               // 默认 512
    void setPlacementMode(PlacementMode mode);    // LocalEnu / Globe

    void load();                                  // 异步加载 tileset.json
    void requestTile(const QString& tileId, double priority);
    void cancelTile(const QString& tileId);
    void clear();

    std::shared_ptr<const Tileset> tileset() const;
    bool isLoaded() const;
    QString lastError() const;

signals:
    void tilesetLoaded(int nodeCount, maplite::Extent extentWgs84);
    void tilesetLoadFailed(const QString& error);
    void tileContentReady(const QString& tileId,
                          std::shared_ptr<const Tile3DContent> content);
    void tileContentFailed(const QString& tileId, const QString& error);
    void progressChanged(int loaded, int requested);
};
```

**加载流程：**

1. `load()`：解析 URL/本地路径；若配置了 endpoint 则先请求 endpoint 获取真实 tileset URL 与 token；
2. 读/下载 `tileset.json` → `TilesetParser::parse`（主线程，体积小）；失败发 `tilesetLoadFailed`；
3. 缓存到磁盘（按 URL 的 SHA1 分目录/文件），成功发 `tilesetLoaded`；
4. `requestTile`：查内存 LRU → 查磁盘缓存 → 入队；队列按 priority 排序；并发上限；
5. 网络请求：`QNetworkAccessManager::get`，设置 `User-Agent: MapLiteQt/0.1`、token/header、超时（如 15s）；成功且 2xx 才写磁盘（`QSaveFile` 原子写）；
6. 解析：`QtConcurrent` 不可用（未链接），使用自有 `QThreadPool` + `QRunnable`；worker 调用 `TileContentParser::parse` + `GltfLoader`；结果通过 `QMetaObject::invokeMethod(this, ..., Qt::QueuedConnection)` 回到主线程，再发 `tileContentReady`；
7. 失败：网络/5xx/429/超时按指数退避重试（500ms→30s，可配置次数/无限），4xx 视为永久失败；解析失败不重试，发 `tileContentFailed`；
8. 缓存：内存 LRU 按 `memoryBudgetMB` 计费（解析后几何 + 纹理估算字节数），淘汰最久未用且不在当前可见集合的条目；GPU 缓存由 `Tile3DRenderer` 另行按预算管理。

**线程安全：** `Tile3DNode` 树只在主线程创建/修改；worker 只接收不可变的 `QByteArray` 与 `TileContentRef`，输出新的 `Tile3DContent`；避免 worker 访问 GUI/QObject。

**磁盘缓存目录建议：**

```text
<cacheRoot>/tiles3d/<urlHash>/
    tileset.json
    content/<contentHash>.bin        // 原始 b3dm/i3dm/pnts/glb
    meta.json                        // 可选：URL、时间戳、ETag
```

---

## 六、渲染管线

### 6.1 与 `MapRenderer` 的集成

在 `MapRenderer` 中新增成员：

```cpp
render::Tile3DRenderer tile3d_;
```

- `initialize(gl)`：`tile3d_.initialize(gl_)`；`release()`：`tile3d_.release()`；
- `render(map, camera)`：
  - **Phase 1（局部 ENU，2D 倾斜）**：在 `drawTiles2D` 之后、`vectorGl_.draw`/`drawModels` 之前（或按图层 zIndex 插入）调用 `tile3d_.draw(map, camera, &globeCamera)`；共享深度缓冲；
  - **Phase 2（球面）**：在 `drawGlobe3D` 之后调用 `tile3d_.drawGlobe(...)`；球面底图先写入深度，3D Tiles 正常深度测试；
  - 透明图元在独立透明通道最后绘制（关闭深度写入，保留深度测试，按距离由远到近排序）；点云可在不透明通道之后、透明通道之前绘制；
  - 进入/退出 3D Tiles 通道时恢复 GL 状态（深度测试/写入、混合、剔除、polygon offset）。
- `MapWidget::syncRendererSources()`：遍历 `map_->layersByZIndex()` 中的 `Tile3DLayer`，把数据源、可见性、透明度、锚点/放置模式传给 `tile3d_`；`tile3d_.setLayerConfigs(...)`。
- 图层显隐/透明度：`BaseLayer` 的 `visible/opacity` 变化触发 `changed()` → `Map::renderRequest` → 重绘；渲染器按图层读取。

### 6.2 GPU 资源与上传

```cpp
struct GpuTileContent {
    Kind kind;
    struct PrimitiveGpu {
        GLuint vao = 0, vbo = 0, ebo = 0;
        int indexCount = 0;
        GLuint texture = 0;
        Tile3DMaterial material;
        // 可选：实例缓冲、点云缓冲
    };
    QVector<PrimitiveGpu> primitives;
    GLuint instanceVbo = 0;
    int instanceCount = 0;
    GLuint pointVao = 0, pointVbo = 0;
    int pointCount = 0;
    double lastUsedFrame = 0;
    size_t gpuBytes = 0;
};
```

- `Tile3DRenderer::enqueueContent(tileId, content)` 仅入队；在 `draw()` 开头（GL 上下文已 current）按每帧上传预算（如 4 个内容/帧或 8 MB/帧）创建 VAO/VBO/EBO/纹理，避免卡顿；
- 纹理上传：`QImage` → RGBA8888 → `glTexImage2D`，`GL_LINEAR_MIPMAP_LINEAR` + mipmap（沿用现有 `uploadTexture` 思路，可抽取公共工具）；
- 缓存淘汰：每帧 `lastUsedFrame = frameIndex`；当总 GPU 字节数超过预算（默认 256 MB）时按 LRU 淘汰非当前帧可见内容，释放 GL 对象；
- 节点 ID 与内容 URI 作为缓存 key；外部 tileset/内容替换时使旧 GPU 资源失效。

### 6.3 着色器设计（GLSL 330 Core）

**1) 网格/实例化顶点着色器（可共用，`uInstanced` 或独立程序）：**

```glsl
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aColor;
#ifdef INSTANCED
layout(location=4) in mat4 aInstance; // 4 个 vec4 属性，实例局部矩阵
#endif
uniform mat4 uMVP;       // camera-relative: VP * tileModel
uniform mat4 uModel;     // 瓦片局部 → 场景（相机相对）
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec3 vWorld;
void main() {
    vec4 p = vec4(aPos, 1.0);
#ifdef INSTANCED
    p = aInstance * p;
#endif
    vec4 w = uModel * p;
    vWorld = w.xyz;
    vNormal = mat3(uModel) * mat3(aInstance_or_identity) * aNormal;
    vUV = aUV;
    vColor = aColor;
    gl_Position = uMVP * p;
}
```

> 实现细节：实例化时 `uMVP = VP * tileModel`，`aInstance` 为实例在 tile 内的变换（double 预乘 RTC 后转 float）；非实例化时 `uModel` 包含 tile 的旋转/缩放与相机相对平移，顶点为 tile-local。法线用逆转置矩阵（或均匀缩放时直接旋转矩阵）并归一化。

**2) 网格片元着色器：**

```glsl
#version 330 core
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
in vec3 vWorld;
out vec4 FragColor;
uniform vec4 uBaseColorFactor;
uniform sampler2D uBaseColorTex;
uniform int uHasTexture;
uniform int uUnlit;
uniform int uAlphaMode;      // 0 opaque, 1 mask, 2 blend
uniform float uAlphaCutoff;
uniform float uOpacity;      // layer opacity
uniform vec3 uLightDir;
uniform vec3 uAmbient;
void main() {
    vec4 base = uBaseColorFactor * vColor;
    if (uHasTexture == 1) base *= texture(uBaseColorTex, vUV);
    float alpha = base.a * uOpacity;
    if (uAlphaMode == 1 && alpha < uAlphaCutoff) discard;
    if (alpha <= 0.001) discard;
    vec3 n = normalize(vNormal);
    vec3 color = base.rgb;
    if (uUnlit == 0) {
        float ndl = max(dot(n, normalize(uLightDir)), 0.0);
        color = base.rgb * (uAmbient + (1.0 - uAmbient) * ndl);
    }
    FragColor = vec4(color, alpha);
}
```

- `alphaMode == Blend` 进入透明通道；`Mask` 在不透明通道用 `discard`；
- `doubleSided`：绘制前对单个图元关闭/开启 `GL_CULL_FACE`（或统一关闭 3D Tiles 通道剔除，保证双面/单面都可见，性能可接受）；
- 光照：使用场景/球面方向光 + 环境项，沿用现有视觉风格；不实现完整 PBR；
- 可选雾/地平线效果：Phase 2 与球面天空一致，按 `vWorld` 或屏幕坐标混合。

**3) 点云着色器：**

```glsl
// VS
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
uniform mat4 uMVP;
uniform float uPointSize;
out vec4 vColor;
void main() {
    vColor = aColor;
    gl_PointSize = uPointSize; // 可选按距离衰减
    gl_Position = uMVP * vec4(aPos, 1.0);
}
// FS：圆形裁剪 + 颜色 + 透明度
```

### 6.4 渲染矩阵与 RTE 计算

每帧对每个可见瓦片：

```cpp
// 输入：tile.worldEcef (double), content.contentToTile (double), placement (double)
Mat4d tileToScene = placement * tile.worldEcef;              // ECEF → 场景（相对锚点/球心）
Vec3d tileOriginScene = tileToScene.transformPoint({0, 0, 0});
Vec3d originRelView = tileOriginScene - viewOriginScene;      // 双精度相减
Mat4d rotationScale = tileToScene.withZeroTranslation();      // 只取 3x3

QMatrix4x4 model;
rotationScale.toFloat3x3Into(model);                          // float
model.setColumn(3, QVector4D(originRelView.x, originRelView.y, originRelView.z, 1.0f));
QMatrix4x4 mvp = camera.viewProjection() * model;
```

- 顶点在 `contentToTile` 之后、`tileToScene` 之前已相对 `tileOrigin` 存储（`contentToTile` 的平移在解析时合并进 `tileOrigin` 或实例矩阵，避免双重平移）；
- 对高精度要求：`originRelView` 用 `double` 计算后转 `float`；场景坐标本身（锚点/相机）保留 `double`；
- 球面 Phase 2 同样用 `GlobeCamera` 的相机相对 `viewProjection`（double 计算），不再使用绝对单位球坐标。

### 6.5 深度、透明与 z-fighting

- 3D Tiles 与地形/球面共享深度缓冲（`GL_DEPTH_TEST`）；不透明通道 `glDepthMask(GL_TRUE)`；
- 透明通道：`glDepthMask(GL_FALSE)`，`glEnable(GL_BLEND)`，`glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)`；按瓦片/图元中心到相机距离由远到近排序；
- `glPolygonOffset(1.0f, 1.0f)` 可用于贴地 3D Tiles，避免与地形/球面共面闪烁；可通过图层参数开关；
- 球面高缩放近远裁剪面：Phase 2 中 `near = max(altitude * 0.01, 1e-7)`，`far = altitude + dynamicRange`（由可见瓦片/地球半径范围决定，而不是固定 `altitude + 2.5`），必要时采用对数深度；局部 ENU 模式保持现有 `MapCamera` 裁剪面，并在 `far` 过大时按可见瓦片收紧；
- 3D Tiles 绘制顺序建议：`sky → globe/terrain → 3D Tiles 不透明 → 点云 → 3D Tiles 透明 → 矢量/模型/屏幕标签`（局部 ENU 模式下按图层 zIndex 可调整模型与 3D Tiles 的先后）。

---

## 七、图层、API 与交互

### 7.1 图层与 Map 扩展

```cpp
// include/maplite/core/Types.h
enum class LayerType {
    ...
    Model3D = 5,
    LayerGroup = 6,
    Tile3D = 7,
};

// include/maplite/layer/BaseLayer.h
class Tile3DLayer : public BaseLayer {
    Q_OBJECT
public:
    explicit Tile3DLayer(QObject* parent = nullptr) : BaseLayer(parent) {}
    LayerType layerType() const override { return LayerType::Tile3D; }

    void setSource(source::Tile3DSource* source);
    source::Tile3DSource* source() const { return source_; }

    // 局部 ENU 参数（Phase 1）
    void setAnchor(double lonDeg, double latDeg, double heightM = 0.0);
    double anchorLon() const; double anchorLat() const; double anchorHeight() const;
    void setHeightOffset(double meters);
    void setPolygonOffsetEnabled(bool enabled);

    // 通用参数
    void setMaxScreenSpaceError(double px);
    void setMaxVisibleTiles(int n);
    void setPointSize(float px);
    void setMemoryBudgetMB(int mb);

private:
    source::Tile3DSource* source_ = nullptr;
    double anchorLon_ = 0.0, anchorLat_ = 0.0, anchorHeight_ = 0.0;
    bool anchorSet_ = false;
    ...
};

// Map.h
std::shared_ptr<layer::Tile3DLayer> tile3DLayer() const;   // 第一个
QVector<std::shared_ptr<layer::Tile3DLayer>> tile3DLayers() const;
```

`Tile3DLayer::setSource` 连接 `Tile3DSource` 的 `tilesetLoaded`/`tileContentReady`/`tileContentFailed` 到图层 `changed()`，确保 `Map::renderRequest` 触发重绘。

### 7.2 `MapWidget` 对外 API

```cpp
// 加载本地 tileset.json 或在线 URL；anchor 省略时自动取根包围体中心
bool load3DTiles(const QString& urlOrLocalPath,
                 double anchorLon = std::numeric_limits<double>::quiet_NaN(),
                 double anchorLat = std::numeric_limits<double>::quiet_NaN());
void clear3DTiles();
void set3DTilesVisible(bool visible);
void set3DTilesOpacity(double opacity);
source::Tile3DSource* tile3DSource() const;

signals:
    void tiles3DLoaded(const QString& sourceUrl, int tileCount);
    void tiles3DLoadFailed(const QString& error);
    void tiles3DClicked(const QString& layerId, const QString& tileId,
                        double lon, double lat, double elevation);
```

**加载流程：**

1. 创建 `Tile3DSource`（parent 为 `MapWidget`），配置 URL/本地路径、缓存目录（沿用 `tileCacheDirectory()`）、token/headers；
2. 创建 `Tile3DLayer`（id `tiles3d-<n>`，name 取文件名/URL 末段，zIndex 15），`map_->addLayer(layer)`；
3. 连接 `tilesetLoaded` → 若未指定锚点则取 `tileset.rootExtentWgs84` 中心，调用 `layer->setAnchor`；更新 `renderer_`；发 `tiles3DLoaded`；
4. 连接 `tileContentReady` → `renderer_.enqueueTile3DContent(layerId, tileId, content)`；`update()`；
5. 连接 `tileContentFailed`/`tilesetLoadFailed` → 发错误信号/状态栏提示；
6. `source->load()`。

**`syncRendererSources()`：** 收集 `Tile3DLayer`，调用 `renderer_.setTile3DLayers(configs)`；`initializeGL()` 时若已有图层，先同步再初始化渲染资源。

**渲染模式约束（Phase 1）：**

- `LocalEnu` 仅在 `Mode2D`（含 `pitch > 0` 倾斜）且视图投影为 `EPSG:3857` 时渲染；
- 切换到 `Mode3D`（球面）时：Phase 1 先隐藏并提示"球面模式暂不支持局部 3D Tiles"（或提供开关保持 2D 倾斜）；Phase 2 完成后自动切到 `Globe` 放置；
- 投影切换为非 3857 时给出提示并暂停该图层渲染，避免错误坐标。

### 7.3 拾取

**Phase 1（局部 ENU）：**

- `MapCamera::screenToRay(sx, sy)` 已支持 2D 倾斜视图，返回局部 RTE 场景射线；转为相对锚点场景坐标；
- 遍历当前可见瓦片（由 `Tile3DRenderer` 保留的渲染列表），先测场景 AABB/OBB，再对候选瓦片将射线逆变换到 tile-local（`tileToAnchor.inverse()` double）做三角形 Möller–Trumbore 测试（顶点在 CPU 侧保留的 `Tile3DContent` 中）；返回最近交点；
- 交点转 ECEF → 大地坐标 `(lon, lat, elev)`；有 `batchIds` 时返回对应 batch/feature 标识（Phase 2 完善 batch table 属性）；
- 点云：取投影到屏幕距离最近且在阈值内的点；
- `MapWidget::mousePressEvent` 在现有 `modelClicked`/`featureClicked` 之后调用 `renderer_.pickTile3D(...)`；命中则发 `tiles3DClicked`。

**Phase 2（球面）：**

- `GlobeCamera::screenToRay` 在球面场景生成射线；将瓦片世界矩阵转到球面场景（含 RTE 偏移）；同样做包围体 + 三角形测试；
- `MapWidget` 3D 模式的 `mapClicked`/`cursorGeoMoved` 改为使用球面射线与椭球求交（修正现有使用 Web Mercator 相机的问题）。

### 7.4 Demo / LayerListModel

- `LayerListModel` 只需 `layerTypeToString` 增加 `Tile3D` 显示；其余显隐/透明度/排序沿用现有逻辑；
- Demo `MainWindow` 工具栏增加“加载 3D Tiles”，文件对话框选 `tileset.json`，或输入 URL；加载后状态栏显示 tile 数/错误；可加“定位到 3D Tiles”按钮，用 `flyTo` 到根范围中心；
- 提供离线演示数据：`assets/tiles3d/demo_building/tileset.json` + 一个几 KB 的 `building.b3dm`（由测试辅助函数/脚本生成，避免提交大资产）。

---

## 八、Phase 2：球面 3D 路径补强

### 8.1 `GlobeCamera`

```cpp
// include/maplite/render/GlobeCamera.h
struct GlobeCamera {
    QMatrix4x4 viewProjection; // 相机相对（RTE）
    QMatrix4x4 view;
    QMatrix4x4 projection;
    QVector3D eyeScene;        // 场景坐标（单位椭球/球）
    Vec3d eyeDouble;           // 双精度场景坐标
    double altitude = 0.0;     // 场景单位
    double fovYDeg = 45.0;
    QSize viewport{1, 1};
    Vec3d centerSurface;       // 视图中心表面点

    void updateFromView(const View& view, const QSize& viewport);
    Ray screenToRay(double sx, double sy) const; // 场景坐标射线
    bool intersectEllipsoid(const Ray& ray, Vec3d& hit) const;
};
```

- `MapRenderer::drawGlobe3D` 使用 `GlobeCamera` 替代内联计算（`src/render/MapRenderer.cpp:1430-1484`）；
- `MapRenderer` 暴露 `const GlobeCamera& globeCamera() const`（渲染后有效或按需计算）；
- `MapWidget` 在 `Mode3D` 的鼠标按下/移动/拾取中使用 `GlobeCamera`，不再走 `MapCamera::screenToGround`。

### 8.2 椭球地球与 RTE

- `buildGlobeTileMesh`（`src/render/MapRenderer.cpp:1298-1420`）改用 `proj::ellipsoidPoint(lon, lat, h)`（高度按米/`a` 缩放）；
- 地球网格/极冠/大气/底图贴图适配椭球半径；
- 球面瓦片与 3D Tiles 统一相机相对矩阵：瓦片顶点保留局部坐标，CPU 双精度合成 `tileToScene` 与 `cameraRelative`；避免绝对单位球坐标的 `float` 抖动；
- 调整球面近远裁剪面，支持对数深度或按可见范围收紧；更新相关测试。

### 8.3 球面 3D Tiles 渲染与交互

- `PlacementMode::Globe`：`placement = scale(1 / kWgs84A)`；`tileToScene = placement * worldEcef`；
- `Tile3DRenderer::drawGlobe` 在 `drawGlobe3D` 后绘制，共享深度缓冲；
- 球面拾取与 `MapWidget` 信号按 7.3 实现；
- 局部 ENU 与球面模式切换：图层记录 `PlacementMode`；`View::mode` 改变时若目标模式不支持，保留图层但隐藏并发出提示，或 Phase 2 后自动切换。

---

## 九、测试方案

### 9.1 新增测试目标 `test_3dtiles`

接入 `CMakeLists.txt`（与现有 `mlqt_add_test` 一致，离屏 `QT_QPA_PLATFORM=offscreen`）。用例分层：

| 用例 | 覆盖内容 | 类型 |
| :--- | :--- | :--- |
| `ecefGeodeticEnuRoundTrip` | 大地坐标↔ECEF↔ENU 往返误差 < 1e-6 m；ENU 基正交；`ellipsoidPoint` 已知点校验 | 纯 CPU |
| `localEnuPlacementAlignment` | 已知 lon/lat 的 ECEF 点经 `LocalEnu` 放置后与 `fromLonLat` 对应关系；RTE 平移数值稳定性（zoom 18/22） | 纯 CPU |
| `parseTilesetBoxSphereRegion` | `tileset.json` 的 box/sphere/region、transform 累乘、refine、1.1 contents、非法/缺字段/超深保护 | 纯 CPU |
| `parseB3dmAndGlb` | 构造最小 GLB + b3dm：头校验、RTC_CENTER、批次表偏移、顶点/索引/材质/纹理解析；截断/越界返回错误 | 纯 CPU |
| `parseI3dmPntsCmpt` | 实例矩阵解析、点云属性、cmpt 递归；超上限保护 | 纯 CPU |
| `gltfMaterialAndExtensions` | baseColorFactor/纹理、alphaMode、doubleSided、顶点色、节点变换；不支持扩展返回明确错误 | 纯 CPU |
| `traversalSseAndRefine` | 合成树：视锥裁剪、SSE 阈值、REPLACE/ADD、父占位、请求优先级、深度限制 | 纯 CPU |
| `sourceLocalAndCache` | 本地 `file://` 加载 tileset、磁盘缓存命中、失败退避、取消请求（可用本地 QTcpServer 或临时文件） | 纯 CPU/本地 |
| `layerAndWidgetApi` | `load3DTiles` 创建图层/信号、锚点自动推断、显隐/透明度同步；GL 不可用时跳过渲染断言 | 集成 |
| `pickTile3D` | 合成三角形/包围体射线命中、最近交点、lon/lat 反算 | 纯 CPU |
| `globeCameraAndEllipsoid`（Phase 2） | `GlobeCamera` 射线/投影、椭球表面点、球面 RTE 矩阵一致性 | 纯 CPU |

### 9.2 测试数据

- 在测试代码中生成最小 GLB（一个带 UV/法线的立方体/双三角形，约 1–2 KB）与 b3dm 包装，不依赖网络与大型二进制；
- 本地 `tileset.json` 临时目录/资源目录 `assets/tiles3d/`；
- 渲染冒烟测试：尝试创建 `QOpenGLContext` + 离屏 surface；若环境不支持（CI 无 GL）使用 `QSKIP`，不阻塞现有测试；
- 所有新增测试在 Qt 5.15 与 Qt 6 双构建下运行。

---

## 十、文件清单与构建改动

### 10.1 新增文件（Phase 1）

```text
include/maplite/core/Ecef.h
include/maplite/core/Mat4d.h
include/maplite/source/Tiles3D/Tileset.h
include/maplite/source/Tiles3D/TileContent.h
include/maplite/source/Tiles3D/GltfLoader.h
include/maplite/source/Tiles3D/Tile3DSource.h
include/maplite/source/Tiles3D/Tile3DTraversal.h
include/maplite/render/Tile3DRenderer.h
src/core/Ecef.cpp
src/source/Tiles3D/Tileset.cpp
src/source/Tiles3D/TileContent.cpp
src/source/Tiles3D/GltfLoader.cpp
src/source/Tiles3D/Tile3DSource.cpp
src/source/Tiles3D/Tile3DTraversal.cpp
src/render/Tile3DRenderer.cpp
tests/test_3dtiles.cpp
```

### 10.2 修改文件

| 文件 | 改动 |
| :--- | :--- |
| `include/maplite/core/Types.h` | `LayerType::Tile3D`、`layerTypeToString` |
| `include/maplite/layer/BaseLayer.h`、`src/layer/BaseLayer.cpp` | `Tile3DLayer` 类与源连接 |
| `include/maplite/core/Map.h`、`src/core/Map.cpp` | `tile3DLayer()` / `tile3DLayers()` |
| `include/maplite/render/MapRenderer.h`、`src/render/MapRenderer.cpp` | 持有 `Tile3DRenderer`；`initialize/release/render` 接入；`setTile3DLayers` |
| `include/maplite/qt/MapWidget.h`、`src/qt/MapWidget.cpp` | `load3DTiles`/`clear3DTiles`/信号/同步/拾取/GL 初始化 |
| `src/qt/LayerListModel.cpp`（如需） | Tile3D 类型显示（`layerTypeToString` 已覆盖则无需） |
| `demo/MainWindow.h/.cpp` | “加载 3D Tiles”菜单/工具栏与状态提示 |
| `CMakeLists.txt` | 新增源文件、`test_3dtiles`；可选 `MLQT_ENABLE_3DTILES`（默认 ON） |
| `README.md`、`docs/TECHNICAL_DESIGN.md` | 功能说明与设计文档更新 |

### 10.3 CMake 选项

```cmake
option(MLQT_ENABLE_3DTILES "Enable 3D Tiles support" ON)
# Phase 1 不引入新外部依赖：Qt Core/Gui/Network + zlib（已有）
# Phase 3 可选：
# option(MLQT_HAVE_DRACO ...)
# option(MLQT_HAVE_BASISU ...)
# option(MLQT_HAVE_MESHOPT ...)
```

- `MLQT_SOURCES` 增加上述 `.cpp`；
- 测试增加 `mlqt_add_test(test_3dtiles tests/test_3dtiles.cpp)`；
- 不修改 Qt 组件依赖（已有 `Core/Gui/Widgets/Network/Sql`；Qt6 额外 OpenGL/OpenGLWidgets）；
- 线程使用 `QThreadPool`（Qt Core），不引入 `QtConcurrent`。

---

## 十一、实施里程碑与验收

### M0：PoC（4–7 人日）

- 完成 `Ecef`/`Mat4d`、`TilesetParser`（显式树 + box/sphere）、`b3dm` + 最小 GLB 解析；
- `LocalEnu` 放置 + RTE，在 2D 倾斜场景渲染一个建筑/双三角形，与底图对齐；
- 用 `test_3dtiles` 锁定坐标/解析/放置；
- **退出标准**：对齐误差 ≤ 2 px（参考缩放）；zoom 18–20 无抖动；纹理/纯色可见；Qt5/6 编译通过。

### M1：MVP（10–18 人日）

- SSE 遍历（REPLACE/ADD/父占位/视锥裁剪/请求优先级）；
- `Tile3DSource` 本地/HTTP、磁盘缓存、重试、线程池解析；
- 材质：baseColor/纹理/alpha mask+blend/双面/顶点色；
- `Tile3DLayer`、`MapWidget::load3DTiles`、显隐/透明度、Demo 入口；
- 基础拾取；离线 fixture；全量测试；
- **退出标准**：本地与在线 tileset 可加载；缩放/旋转/倾斜 LOD 平滑；拾取可用；30 FPS（典型场景，1280×800，目标硬件）；Qt5/6 全量 CTest 通过。

### M2：生产可用（20–30 人日）

- `GlobeCamera` + 椭球地球 + 球面 RTE；
- `i3dm` 实例化、`pnts` 点云、`cmpt`、外部 tileset、多 content；
- 球面拾取、3D `mapClicked`/光标经纬度修正；
- 深度精度/透明排序/缓存预算/性能调优；
- 完善测试与文档；
- **退出标准**：城市级 tileset 流畅浏览，无 z-fighting/抖动；点云/实例化/外部 tileset 正常；Qt5/6 双版本全量测试通过。

### M3：可选扩展

- 1.1 隐式瓦片（subtree）、metadata/styling、Draco/KTX2/meshopt、Cesium ion UI、点云 LOD 优化。

### 默认参数建议

| 参数 | 默认值 |
| :--- | :--- |
| `maxScreenSpaceError` | 16 px |
| `maxVisibleTiles` | 512 |
| 网络并发 | 8 |
| 解析线程 | 2 |
| 请求超时 | 15 s |
| 重试退避 | 500 ms → 30 s |
| CPU 内存预算 | 256 MB |
| GPU 缓存预算 | 256 MB |
| 每帧上传预算 | 4 个内容 / 8 MB |
| 单瓦片点数上限 | 5,000,000 |
| 树深度上限 | 64（遍历可配 32） |

---

## 十二、风险与应对（实现视角）

| 风险点 | 应对 |
| :--- | :--- |
| ECEF/椭球/球面偏差 | 先实现并单测 `Ecef`；PoC 用控制点校验；Phase 2 直接升级椭球，不走 A1 近似 |
| 大坐标 `float` 抖动 | 顶点 tile-local；矩阵 CPU `double` 合成；RTE 平移 `double` 相减后转 `float` |
| glTF 材质/扩展超范围 | 内置解析器明确支持列表；`extensionsRequired` 不支持直接失败并提示；Phase 3 按需接 Draco/KTX2/meshopt |
| 海量瓦片/点云卡顿 | 遍历与解析分离；每帧上传预算；LRU 淘汰；点云分块；实例化；性能测试纳入验收 |
| 透明/深度/共面闪烁 | 不透明/透明分通道；透明排序关闭深度写入；`glPolygonOffset`；动态收紧近远裁剪面 |
| 球面路径既有交互不准确 | Phase 2 先抽取 `GlobeCamera` 并让 `MapWidget` 统一使用，再接入 3D Tiles 拾取 |
| 线程与 GL 上下文安全 | 解析只碰纯数据；GPU 上传/释放只在 `paintGL`；信号回主线程再入队 |
| Qt5/Qt6 兼容 | 沿用 `QtCompat.h`、避免 Qt6-only API；CI/本地双构建全量测试 |
| 现有功能回归 | 新增渲染器与图层类型，不修改现有 `Model3DLayer`/`VectorGlRenderer` 行为；局部 ENU 仅在 2D 模式启用；现有测试全部保留 |

---

## 十三、推荐执行顺序

1. 先落地 `Ecef`/`Mat4d` + `Tileset`/`b3dm`/`GltfLoader` 纯 CPU 模块与单元测试（无 GL 依赖）；
2. 实现 `LocalEnu` 放置与 `Tile3DRenderer` 最小渲染（纯色/纹理），完成 M0 PoC；
3. 接入 `Tile3DSource` 异步网络/缓存与 `Tile3DTraversal` SSE，完成 M1 MVP；
4. 并行/随后抽取 `GlobeCamera`、升级椭球与球面 RTE，再接入 `PlacementMode::Globe`、实例化/点云/外部 tileset，完成 M2；
5. 视业务需求推进 1.1 与压缩扩展（M3）。


---

## 十四、实现状态（2026-12-23）

已按本方案完成 Phase 1 与 Phase 2 的主要实现，并通过 Qt 5.15 / Qt 6 双版本构建与全量 CTest：

- 已落地：`core/Ecef`、`core/Mat4d`；`source/Tiles3D/Tileset`、`TileContent`、`GltfLoader`、`Tile3DSource`、`Tile3DTraversal`；`render/GlobeCamera`、`Tile3DRenderer`；`Tile3DLayer` 与 `MapWidget` 3D Tiles API/信号/拾取；Demo 本地与在线入口；本地纹理演示数据 `assets/tiles3d/demo/`。
- 在线免费服务：`https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json`（`test_3dtiles` 设置 `MLQT_TEST_ONLINE=1` 可验证；Demo “在线3D Tiles” 按钮可直接加载）。
- 与最初方案的主要调整/补充：
  1. 球面路径直接升级为 WGS84 椭球（`ellipsoidPointFromLonLat`），避免 ECEF/a 与单位球之间的径向偏差导致高缩放级别 3D Tiles 落在球体内部而被裁剪；
  2. 内置 GLB/glTF 解析器已实现纹理、alphaMode、doubleSided、顶点色、节点矩阵与 `CESIUM_RTC`；
  3. `Tile3DSource` 增加了 `Tileset::nodeIndex` 加速节点查找与 `touchTile` 维护内存 LRU；
  4. 球面模式仍沿用现有地球网格的绝对单位椭球坐标（未对地球底图本身做 RTE 重构），高缩放极限下的底图/瓦片精度受 `float` 限制，后续可继续优化；
  5. 支持 `MapWidget::load3DTiles(..., headers)` 传入 Authorization/Cookie 等请求头；`GltfLoader` 支持 `asset.gltfUpAxis`、外部图片/缓冲并发预取；检测到 Draco 时解码 `KHR_draco_mesh_compression`；兼容 `asset.version = "0.0"` 外部 tileset；
  6. 修复密集场景闪烁：`Tile3DRenderer` 每帧将可见与请求中的瓦片 pin 到 `Tile3DSource`，内存预算淘汰跳过 pinned 瓦片；加载期间 `Tile3DTraversal` 在 `REPLACE` 子节点未全部 complete 时保留父瓦片为 placeholder 并同时输出已就绪子节点，`Tile3DRenderer` 先以 `glPolygonOffset(2,2)` 绘制 placeholder，再绘制普通子瓦片（避免空洞与父子 z-fighting），全部子节点 complete 后移除父瓦片。
- 内网服务实测（2026-12-23）：`http://10.19.5.43:8000/citygis/dataApi/JAQCIM3/tileset.json`（5 个外部 tileset，`asset.version=0.0`、`gltfUpAxis=Z`、b3dm 使用 `KHR_draco_mesh_compression` 且纹理为外部 JPG/PNG，需 Authorization/Cookie）。通过 `MapWidget::load3DTiles(url, qQNaN(), qQNaN(), headers)` 可加载，2D 倾斜与 3D 球面模式均成功渲染；`manual_3dtiles_render` 支持 `MLQT_TILES3D_HEADERS` 环境变量传入请求头。
- 未纳入本期（Phase 3 可选）：3D Tiles 1.1 隐式瓦片（subtree）、metadata/styling、KTX2/meshopt 解码、Cesium ion endpoint UI。


### 实测性能基准（2026-12-23，本机 Apple Silicon，1280×800）

命令：

```bash
./build-qt6/benchmark_3dtiles   "https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json"
./build-qt6/benchmark_3dtiles   "https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json" 3d
./build-qt6/benchmark_3dtiles "$PWD/assets/tiles3d/demo/tileset.json"
```

实测输出（在线示例，2D 倾斜）：

```text
traversal: 1000 iterations, 1365 nodes, avg 0.062 ms, avg visible 64.0
loaded 5/5 tiles in 403.0 ms, source memory 50.5 KB
render: 120 frames in 1086.3 ms, avg 9.05 ms, 110.5 FPS, visible 5, gpuEntries 5, gpuCache 49.2 KB
```

实测输出（在线示例，3D 球面）：

```text
traversal: 1000 iterations, 1365 nodes, avg 0.063 ms, avg visible 64.0
loaded 5/5 tiles in 902.0 ms, source memory 50.5 KB
render: 120 frames in 229.0 ms, avg 1.91 ms, 524.1 FPS, visible 5, gpuEntries 5, gpuCache 49.2 KB
```

实测输出（本地纹理演示数据）：

```text
traversal: 1000 iterations, 1365 nodes, avg 0.061 ms, avg visible 64.0
loaded 1/1 tiles in 204.1 ms, source memory 1.3 KB
render: 120 frames in 849.1 ms, avg 7.08 ms, 141.3 FPS, visible 1, gpuEntries 1, gpuCache 1.0 KB
```

说明：渲染帧耗时包含 `QOpenGLWidget::repaint()` 同步调用与事件处理开销；在线加载耗时含网络请求，重复加载可命中磁盘缓存。
