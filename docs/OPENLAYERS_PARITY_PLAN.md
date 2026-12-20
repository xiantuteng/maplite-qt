# MapLiteQt 对标 OpenLayers 技术方案与执行计划

> 对标基准：[OpenLayers Latest API Doc](https://openlayers.org/en/latest/apidoc/)  
> 目标：在不破坏现有 Qt 5.15 / Qt 6.x 兼容性和 2D/3D OpenGL 管线的前提下，系统性补齐 OpenLayers 核心 API 能力，形成可测试、可组合、可演示的 C++/Qt 地图框架。

---

## 一、现状与差距矩阵（Gap Analysis）

| OpenLayers 模块 | OpenLayers 核心能力 | 当前 MapLiteQt 状态 | 本期补齐范围 |
| :--- | :--- | :--- | :--- |
| **`ol/proj` & `ol/sphere`** | `fromLonLat` / `toLonLat` / `transformExtent`；球面距离 `getDistance`、线长 `getLength`、面积 `getArea` | 已有 `ProjectionRegistry`（3857/4326/3395/UTM + 可选 PROJ） | 补齐 `fromLonLat` / `toLonLat` / `transformExtent` 与 `maplite::sphere`（Haversine 测距、折线测长、球面多边形测面积） |
| **`ol/View`** | `calculateExtent`、可配置 `minZoom`/`maxZoom`、`extent` 边界约束、`constrainResolution` | 已有 `center`/`zoom(0-22)`/`resolution`/`rotation`/`pitch`/`mode`/`fitExtent` | 补齐 `calculateExtent(w, h)`、可配置 `minZoom`/`maxZoom`、`extent` 约束、`constrainResolution` |
| **`ol/geom`** | `Point`, `LineString`, `Polygon`, `MultiPoint`, `MultiLineString`, `MultiPolygon`, `Circle`, `GeometryCollection`; `intersectsExtent`, `getClosestPoint`, 长度/面积 | 仅有 `Point`, `LineString`, `Polygon`（耳切仅外环，未支持洞） | 补齐 `MultiPoint`, `MultiLineString`, `MultiPolygon`, `Circle`, `GeometryCollection`、`intersectsExtent()`、`getClosestPoint()` |
| **`ol/format`** | `GeoJSON`, `WKT`, `KML`, `GPX`, `MVT` | 已有 `GeoJsonFormat`（基础）与 `MvtFormat`（v2.1 + zlib + encode） | 扩展 `GeoJsonFormat` 支持 `Multi*` 与 `GeometryCollection` 读写；新增 **`WktFormat`**（全几何类型读写） |
| **`ol/style` & `ol/feature`** | `Fill`, `Stroke`（`lineDash`/`lineCap`/`lineJoin`）, `Circle`, `RegularShape`, `Text`, `StyleFunction` | 已有基础 `Fill`/`Stroke`/`CircleStyle`/`TextStyle` | 扩展 `Stroke`（`lineDash`/`lineCap`/`lineJoin`）；新增 `RegularShapeStyle`、`StyleFunction`；`VectorLayer` 支持 `setStyle` / `setStyleFunction` |
| **`ol/source`** | `Vector`（范围/最近要素查询）, `Cluster`（点聚合）, `TileWMS`（WMS URL）, `XYZ`, `VectorTile` | 已有 `VectorSource`（基础增删查）、`XYZTileSource`、`OfflineDirectoryTileSource`、`MBTilesTileSource`、`VectorTileSource` | 扩展 `VectorSource`（`forEachFeatureInExtent`、`getClosestFeatureToCoordinate`）；新增 **`ClusterSource`**、**`TileWMSSource`** |
| **`ol/layer`** | `BaseLayer`, `LayerGroup`, `Tile`, `Vector`, `VectorTile` | 已有 `BaseLayer`、`TileLayer`、`VectorLayer`、`VectorTileLayer`、`TerrainLayer`、`Model3DLayer` | 新增 **`LayerGroup`**（嵌套图层、递归显隐与透明度）；`VectorLayer` 集成样式函数；`VectorTileLayer` 绑定 `VectorTileSource*` |
| **`ol/Overlay`** | 锚定地图地理坐标的浮层/弹窗（`position`, `offset`, `positioning`, `visible`） | 无 | 新增 **`Overlay`** 与 `Map::addOverlay`/`removeOverlay`/`overlays` |
| **`ol/interaction`** | 可插拔交互框架：`Select`, `Draw`（点/线/面/圆）, `DragZoom`/`DragBox` | 鼠标拖拽/缩放硬编码在 `MapWidget` | 新增 **`Interaction`** 基类与 **`SelectInteraction`**、**`DrawInteraction`**、`Map::addInteraction`/`removeInteraction` |
| **`ol/control`** | `ScaleLine`（动态比例尺）、`MousePosition`、`Zoom`、`Rotate`、`Attribution` | 无独立控件模型 | 新增 **`Control`** 抽象、`ScaleLineCalculator`（米/千米动态刻度计算）与 `Map::addControl`/`removeControl` |
| **`ol/Map`** | `forEachFeatureAtPixel`、`getFeaturesAtPixel`、`getCoordinateFromPixel`、`getPixelFromCoordinate` | 仅管理图层栈 | 补齐 `Map` 上的 `Overlay`/`Interaction`/`Control` 管理及像素-坐标互转/要素命中接口（由 `MapWidget` 委托/同步） |

---

## 二、模块设计与文件规划

保持现有 `include/maplite/<module>/` 与 `src/<module>/` 分层，不引入任何额外第三方依赖，确保 Qt 5.15 与 Qt 6.x 双版本零告警通过。

### 2.1 `core` 与 `proj` 增强
- `include/maplite/core/Sphere.h` + `src/core/Sphere.cpp`
  - `maplite::sphere::getDistance(lon1, lat1, lon2, lat2)`（Haversine，默认地球半径 `6371008.8 m`）
  - `maplite::sphere::getLength(coords, projectionCode)`
  - `maplite::sphere::getArea(polygon, projectionCode)`（球面超额/Shoelace 近似）
- `include/maplite/core/Projection.h` + `src/core/Projection.cpp`
  - 增加便捷函数：`fromLonLat(lon, lat)`、`toLonLat(coord)`、`transformExtent(extent, fromCode, toCode)`
- `include/maplite/core/View.h` + `src/core/View.cpp`
  - 增加：`calculateExtent(int widthPx, int heightPx) const`
  - 增加：`minZoom()`/`setMinZoom(double)`、`maxZoom()`/`setMaxZoom(double)`
  - 增加：`constrainExtent()`/`setConstrainExtent(const Extent&)`、`clearConstrainExtent()`
  - 增加：`constrainResolution()`/`setConstrainResolution(bool)`
- `include/maplite/core/Map.h` + `src/core/Map.cpp`
  - 增加：`Overlay`、`Interaction`、`Control` 列表的 `add*` / `remove*` / `clear*` / getters 与信号
  - 增加：`getCoordinateFromPixel` / `getPixelFromCoordinate` 委托（基于 `View` + `Map` viewport size）与 `setViewportSize(int w, int h)`
  - 增加：`getFeaturesAtPixel(const QPointF& pixel, double tolerancePx = 6.0)` / `hasFeatureAtPixel(...)`

### 2.2 `geom` 与 `format` 增强
- `include/maplite/geom/Geometry.h` + `src/geom/Geometry.cpp`
  - 基类增加：`virtual bool intersectsExtent(const Extent& ext) const`、`virtual Coordinate closestPoint(const Coordinate& c) const`
  - 新增：`MultiPoint`、`MultiLineString`、`MultiPolygon`、`Circle`（center + radius）、`GeometryCollection`
- `include/maplite/feature/GeoJsonFormat.h` + `src/feature/GeoJsonFormat.cpp`
  - `readGeometry` / `readFeatures` / `writeFeatures` 支持 `MultiPoint`、`MultiLineString`、`MultiPolygon`、`GeometryCollection`
- `include/maplite/format/WktFormat.h` + `src/format/WktFormat.cpp`
  - 纯 C++ 递归下降解析器与序列化器，支持：`POINT`, `LINESTRING`, `POLYGON`（含洞）, `MULTIPOINT`, `MULTILINESTRING`, `MULTIPOLYGON`, `GEOMETRYCOLLECTION`（含可选 Z 与投影变换选项 `WktReadOptions`）

### 2.3 `style` 与 `layer` 增强
- `include/maplite/feature/Style.h`
  - `Stroke` 增加 `QVector<float> lineDash`、`Qt::PenCapStyle lineCap`、`Qt::PenJoinStyle lineJoin`
  - 新增 `RegularShapeStyle`（points, radius, radius2, angle, fill, stroke）
  - 新增 `using StyleFunction = std::function<style::Style(const Feature&, double resolution)>;`
- `include/maplite/layer/BaseLayer.h` + `src/layer/BaseLayer.cpp`
  - `VectorLayer` 增加 `setStyle(const style::Style&)`、`setStyleFunction(style::StyleFunction)`、`resolveStyle(const Feature&, double resolution) const`
  - `VectorTileLayer` 增加 `setSource(source::VectorTileSource*)`、`source()`
  - 新增 **`LayerGroup`**（继承 `BaseLayer`）：`addLayer`/`removeLayer`/`layers`/`clearLayers`，计算有效显隐与透明度（`effectiveVisible` / `effectiveOpacity`）

### 2.4 `source` 增强
- `include/maplite/source/VectorSource.h` + `src/source/VectorSource.cpp`
  - 增加 `forEachFeatureInExtent`、`getClosestFeatureToCoordinate`
- `include/maplite/source/ClusterSource.h` + `src/source/ClusterSource.cpp`
  - 继承 `VectorSource`（或持有内部 `VectorSource*` 并输出聚合后的 `Feature`），支持 `distancePx`、`minDistancePx`、`source()`、`updateForResolution(double resolution)`，聚合要素的 `properties()["features"]` 记录数量与成员 ID 列表
- `include/maplite/source/TileWMSSource.h` + `src/source/TileWMSSource.cpp`
  - 对标 `ol/source/TileWMS`：`setUrl`、`setParams`（`LAYERS`, `STYLES`, `FORMAT`, `TRANSPARENT`, `VERSION`）、`getTileUrl(const TileCoord& coord, const Projection& proj, int tileSize)`，支持 WMS 1.1.1（`SRS`）与 1.3.0（`CRS` 及 `EPSG:4326` 轴序处理）

### 2.5 `Overlay` / `Interaction` / `Control`
- `include/maplite/core/Overlay.h` + `src/core/Overlay.cpp`
  - `id`, `position`（地图坐标）, `offset`（像素）, `positioning`（TopLeft/Center/BottomCenter 等）, `visible`
  - 计算屏幕锚点 `computeScreenPosition(const QPointF& projectedPx, const QSizeF& overlaySize) const`
- `include/maplite/interaction/Interaction.h` + `src/interaction/Interaction.cpp`
  - 基类 `Interaction`（`active`, `setMap`, `handlePointerDown/Move/Up/DoubleClick`）
  - **`SelectInteraction`**：单击/容差命中要素，维护 `selectedFeatures`，发送 `selectionChanged`
  - **`DrawInteraction`**：支持 `Point` / `LineString` / `Polygon` / `Circle` 状态机（点击加点、移动预览、双击/回车完成并自动写入目标 `VectorSource`，`Escape` 取消，发出 `drawStart` / `drawEnd` / `drawAbort`）
- `include/maplite/control/Control.h` + `src/control/Control.cpp`
  - 基类 `Control`（`id`, `visible`, `position`）
  - **`ScaleLineControl`**：根据 `View::resolution`、`center` 纬度、`units`（Metric / Imperial）计算友好的比例尺刻度（1/2/5 × 10^n）与像素宽度

---

## 三、分步执行计划

1. **Step A（核心与空间算法）**：实现 `Sphere`、`Projection` 便捷函数、`View` 约束与 `calculateExtent`。
2. **Step B（几何与格式）**：扩展 `Geometry`（Multi*/Circle/GeometryCollection + `intersectsExtent`/`closestPoint`）、扩展 `GeoJsonFormat`、新增 `WktFormat`。
3. **Step C（样式、图层与数据源）**：扩展 `Style`（虚线/`RegularShape`/`StyleFunction`）、`VectorLayer`/`VectorTileLayer`、新增 `LayerGroup`、`ClusterSource`、`TileWMSSource`、`VectorSource` 查询接口。
4. **Step D（交互、浮层与控件）**：新增 `Overlay`、`Interaction`（`Select`/`Draw`）、`Control`（`ScaleLine`）并在 `Map` 中集成管理与像素命中查询。
5. **Step E（测试与双版本构建验证）**：
   - 新增配套 QtTest 并接入 `CMakeLists.txt`：
     - `test_ol_core_and_sphere`
     - `test_ol_geom_and_wkt`
     - `test_ol_style_layer_and_sources`
     - `test_ol_overlay_interaction_control`
   - 在 `MapWidget` 上挂接只读/可选的比例尺 HUD 或最小集成（确保不破坏现有 Demo 行为与 OpenGL 3.3 Core 限制）。
   - 执行 **Qt 6** 与 **Qt 5.15** 双版本编译与全量 `ctest --output-on-failure`（或 `./scripts/verify_all.sh`）。

---

## 四、验收标准（交由 `model:codex/gpt-6.3-astra` 验收）

1. **API 对标完整性**：本方案第二节列出的所有新增类、方法、枚举与信号均有完整声明与实现，无空壳或 TODO 桩。
2. **正确性验证**：
   - `WktFormat` 所有几何类型往返读写一致，非法输入安全返回空/不崩溃；
   - `GeoJsonFormat` 支持 `Multi*` 与 `GeometryCollection` 往返；
   - `ClusterSource` 在不同 resolution 下正确聚合与拆分点要素；
   - `TileWMSSource` 生成合法的 WMS 1.1.1 / 1.3.0 `GetMap` URL（含 1.3.0 `EPSG:4326` 轴序翻转）；
   - `DrawInteraction` 状态机完整（点/线/面/圆绘制、取消、自动写入 `VectorSource`）；
   - `SelectInteraction` 与 `Map::getFeaturesAtPixel` 命中与容差逻辑准确；
   - `ScaleLineControl` 在赤道与高纬度下比例尺计算合理；
   - `LayerGroup` 递归管理正确；
   - `Overlay` 各种 positioning 对齐偏移计算准确；
   - `Sphere` 距离/长度/面积误差在合理范围。
3. **兼容性与稳定性**：
   - 不破坏任何现有公共 API 与原有 11 个测试；
   - Qt 6 与 Qt 5.15 双版本均编译通过且全量 `ctest` 100% PASS。
