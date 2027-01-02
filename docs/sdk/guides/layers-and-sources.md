---
title: 图层与数据源指南
description: 全面覆盖全部图层类型、在线/离线瓦片源、WMS/WMTS/ArcGIS/WFS/PMTiles/Zoomify/IIIF/STAC/Zarr、栅格样式与专题可视化的方法参数与示例
---

# 图层与数据源指南

本章按功能点详尽列出 MapLiteQt 全部 **图层类型**、**瓦片与服务数据源**、**栅格处理** 与 **专题可视化** 的参数表与示例。

---

## 1. 通用图层基类 `BaseLayer`

所有图层继承自 `maplite::layer::BaseLayer`，共有属性与方法如下：

| 方法签名（Getter / Setter 配对） | 参数 / 默认值 | 说明 |
| :--- | :--- | :--- |
| `id()` / `setId(const QString& id)` | 字符串 ID | 图层唯一标识（供 `Map::layerById()` 查找） |
| `name()` / `setName(const QString& name)` | 显示名 | 供 `LayerListModel` 显示与重命名 |
| `visible()` / `setVisible(bool visible)` | 默认 `true` | 图层显隐开关 |
| `opacity()` / `setOpacity(double opacity)` | `0.0..1.0`，默认 `1.0` | 图层不透明度 |
| `zIndex()` / `setZIndex(int zIndex)` | 默认 `0` | 渲染层级顺序，数值越大越靠上 |
| `minZoom()` / `setMinZoom(double z)`、`maxZoom()` / `setMaxZoom(double z)` | 默认 `0.0` / `22.0` | 缩放级别可见区间 |
| `clipGeometry()` / `setClipGeometry(std::shared_ptr<geom::Geometry> clip)` | 面几何（可含洞），`nullptr` 清除 | 按地理多边形裁剪渲染与命中 |
| `extentLimit()` / `setExtentLimit(const Extent& extent)` | `Extent::empty()` 清除 | 限制图层可见与可命中范围 |
| `viewportClip()` / `setViewportClip(const QRectF& normalizedClip)` | 归一化 `[0..1]` 矩形，空矩形清除 | 视口矩形裁剪（用于卷帘对比） |

> 子类图层同样提供配对 Getter：`TileLayer::tileSource()` / `source()`，`VectorLayer::source()` / `style()` / `styles()` / `styleFunction()` / `multiStyleFunction()` / `filter()` / `customHitTest()` / `customFeatureRenderer()`，`VectorTileLayer::mapboxStyle()`，`TerrainLayer::terrainSource()` / `setTerrainSource()` / `verticalExaggeration()` / `renderMode()`。

---

## 2. 在线底图与 `XYZTileSource`

### 2.1 内置底图预设（`BaseMapPreset`）

| 枚举值 | 类型 | 说明 |
| :--- | :--- | :--- |
| `OpenStreetMap` | 栅格 XYZ | OpenStreetMap 标准底图 |
| `EsriWorldImagery` | 栅格 XYZ | Esri 卫星影像 |
| `ArcGISWorldStreet` | 栅格 XYZ | ArcGIS 世界街道图 |
| `OfflineGrid` | 程序化 | 内置离线网格底图（零网络依赖） |
| `MapLibreVector` | 矢量 MVT | MapLibre 矢量瓦片底图 |
| `CartoVoyager` | 栅格 XYZ | CARTO Voyager（倍率 ≥150% 自动请求 `@2x`） |
| `OsmVector` | 矢量 MVT | OSM 矢量瓦片底图 |
| `MapTilerVector` | 矢量 MVT | MapTiler 矢量底图（需调用 `setApiKey()`） |
| `MapTilerV4Vector` | 矢量 MVT | MapTiler v4 矢量底图（需调用 `setApiKey()`） |

### 2.2 关键方法参数表

| 方法签名（Getter / Setter 配对） | 参数说明 | 默认值 |
| :--- | :--- | :--- |
| `preset()` / `setPreset(BaseMapPreset)` | 切换内置底图预设 | `OpenStreetMap` |
| `urlTemplate()` / `setUrlTemplate(const QString& tpl)` | 支持 `{z}`、`{x}`、`{y}`、`{-y}`（TMS）、`{s}`、`{key}` 占位符 | — |
| `hasTileUrlBuilder()` / `setTileUrlBuilder(fn)` | 自定义 `std::function<QString(const TileCoord&)>` URL 构建函数 | 空 |
| `apiKey()` / `setApiKey(const QString& key)` | 替换 URL 模板中的 `{key}` 占位符 | `""` |
| `style()` / `setStyle(...)` / `setStyleJson(json, error)` | 为矢量瓦片设置 Mapbox/MapLibre GL v8 样式 | — |
| `styleUrl()` / `setStyleUrl(const QString& tpl)` | 远程 Mapbox/MapLibre 样式 URL 模板 | `""` |
| `projectionCode()` / `setProjectionCode(const QString&)` | 源瓦片投影代码 | `"EPSG:3857"` |
| `tileGrid()` / `setTileGrid(const TileGrid&)` | 自定义瓦片网格 | 默认网格 |
| `offlineMode()` / `setOfflineMode(bool offline)` | `true` 时禁止发起网络请求，仅使用缓存或离线网格降级 | `false` |
| `setRetryBackoff(int initialMs, int maxMs)` | 网络失败指数退避重试间隔（ms） | `500`, `30000` |
| `setMemoryCacheCapacity(int tiles)` | 内存 LRU 瓦片上限 | `256` |
| `diskCacheEnabled()` / `setDiskCacheEnabled(bool enabled)` | 是否启用本地 MBTiles 磁盘缓存 | `true` |
| `cacheDirectory()` / `setCacheDirectory(const QString& dir)` | 自定义缓存目录；为空使用系统默认路径 | `""` |
| `pixelRatio()` / `setPixelRatio(double ratio)` | 内容像素比（范围 `[1.0, 4.0]`） | `1.0` |
| `labelScale()` / `setLabelScale(double scale)` | MVT 与占位瓦片文字倍率 | `1.0` |
| `hiDpiTilesEnabled()` / `setHiDpiTilesEnabled(bool enabled)` | 允许对支持服务请求 `@2x` 瓦片 | `true` |
| `screenSpaceLabelsEnabled()` / `setScreenSpaceLabelsEnabled(bool enabled)` | 剥离 MVT 内置文字改由屏幕空间绘制 | `true` |
| `setFocusTile(int z, double centerTileX, double centerTileY)` | 更新视口中心瓦片以调整请求优先级 | — |
| `preloadExtent(extent, minZoom, maxZoom, priority)` | 按范围与层级批量预加载瓦片 | `priority=0.0` |

---

## 3. 离线瓦片源（目录与 MBTiles / PMTiles）

### 3.1 `OfflineDirectoryTileSource`（`maplite/source/OfflineDirectoryTileSource.h`）

```cpp
bool open(const QString& directory,
          const QString& pathTemplate = QStringLiteral("{z}/{x}/{y}.png"),
          const QString& projectionCode = QStringLiteral("EPSG:3857"));
```

| 参数 | 说明 |
| :--- | :--- |
| `directory` | 离线瓦片根目录 |
| `pathTemplate` | 相对路径模板（默认 `"{z}/{x}/{y}.png"`，支持 `.jpg`/`.webp`/`.pbf` 等） |
| `projectionCode` | 源投影代码（默认 `"EPSG:3857"`） |

打开后可通过 `minZoom()`、`maxZoom()`、`dataExtent()`、`hasTile(coord)`、`getTile(coord)` 访问。

### 3.2 `MBTilesTileSource`（`maplite/source/MBTilesTileSource.h`）

- `bool open(const QString& filePath)`：只读打开 SQLite `.mbtiles` 文件（自动处理 XYZ ↔ TMS 行号翻转）；
- `bool openForWrite(const QString& filePath, const QVariantMap& defaultMetadata = {})`：创建/打开可写包；
- `bool isVector() const`：判断是否为矢量瓦片（PBF）包；
- `QImage getRasterTile(const TileCoord& xyz) const` / `QByteArray getRawTile(const TileCoord& xyz) const`；
- `bool putRasterTile(xyz, image, format = "PNG")` / `bool putRawTile(xyz, data)`。

### 3.3 `PmTilesReader`（`maplite/source/ServiceParsers.h`）

- `Header readHeader(const QString& filePath, bool* ok = nullptr)`：读取 PMTiles v3 文件头（缩放范围、边界、压缩方式、瓦片类型）；
- `QByteArray readTile(const QString& filePath, const TileCoord& coord, Header* outHeader = nullptr, QString* error = nullptr)`：按瓦片坐标读取原始字节（内部压缩支持无压缩与 gzip）；
- `QByteArray readMetadata(const QString& filePath)`：读取 metadata JSON。

---

## 4. OGC 与第三方服务源

### 4.1 WMS（`TileWMSSource` & `MapWidget::addWmsLayer`）

```cpp
QString MapWidget::addWmsLayer(const QString& url,
                               const QVariantMap& params,
                               double opacity = 1.0,
                               const QString& layerId = QString());
```

常用 `params` 键（大小写不敏感）：`LAYERS`、`STYLES`、`VERSION`（`1.1.1` 用 `SRS` / `1.3.0` 用 `CRS` 并自动翻转 `EPSG:4326` 轴序）、`FORMAT`（如 `image/png`）、`TRANSPARENT`、`TIME`。

`TileWMSSource` 额外提供：
- `getTileUrl(coord, projection, tileSize = 256)`
- `getGetMapUrl(extent, widthPx, heightPx, crs, extraParams = {})`
- `getLegendGraphicUrl(layer, style, format = "image/png", transparent = true)`
- `TileWMSSource::parseCapabilities(xmlBytes)`

### 4.2 WMTS（`TileWMTSSource`）

- `bool loadCapabilitiesXml(const QByteArray& xml)`：解析 WMTS 1.0 `GetCapabilities` XML；
- `getKvpTileUrl(layer, style, format, tileMatrixSet, tile, dimensions = {})`：生成 KVP `GetTile` URL；
- `getRestTileUrl(layer, style, format, tileMatrixSet, tileMatrix, row, col)`：生成 RESTful URL；
- `TileWMTSSource::tileGridFor(matrixSet, metersPerUnit = 1.0, geographic = false)`：转换 `TileMatrixSet` 为 `TileGrid`。

### 4.3 其他服务解析器（`maplite/source/ServiceParsers.h`）

| 类 / 函数 | 核心静态方法 | 说明 |
| :--- | :--- | :--- |
| `ArcGisRestSource` | `tileGridFromMetadata()`、`tileUrl()`、`exportImageUrl()`、`featureQueryUrl()`、`parseQueryResponse()`、`buildApplyEditsBody()` | ArcGIS REST 瓦片/影像/要素服务 |
| `WfsSource` | `getFeatureUrl(baseUrl, typeNames, version = "2.0.0", bbox, srsName = "EPSG:4326", count = 1000, startIndex = 0, outputFormat = "application/json")`、`parseGeoJson()` | OGC WFS 2.0 查询与解析 |
| `UtfGrid` | `parse(json, tileSize = 256)`、`queryAtPixel(px, py)` | UTFGrid 交互属性瓦片 |
| `parseTileJson` | `parseTileJson(json)` | 解析 TileJSON 规范 |
| `ZoomifySource` | `tileUrl(baseUrl, zoom, x, y)`、`tileIndex()` | Zoomify 超大图金字塔 |
| `IiifSource` | `parseInfo()`、`imageUrl()`、`tileUrl()` | IIIF Image API 瓦片 |
| `BingMaps` | `quadkey(x, y, zoom)`、`tileUrl(imagerySet, x, y, zoom, key)` | Bing Maps QuadKey 瓦片 |

---

## 5. 单幅影像、栅格样式与时序/Zarr 数据

### 5.1 单幅影像图层（`ImageTileSource` / `MapWidget`）

```cpp
QString MapWidget::addImageLayer(const QImage& image, const Extent& extent,
                                 const QString& sourceProjection = QStringLiteral("EPSG:3857"),
                                 double opacity = 1.0, const QString& layerId = QString());
QString MapWidget::addImageFileLayer(const QString& path, const Extent& extent,
                                     const QString& sourceProjection = QStringLiteral("EPSG:3857"),
                                     double opacity = 1.0, const QString& layerId = QString());
```

### 5.2 栅格样式与地形分析（`maplite/style/RasterStyle.h`）

`RasterStyle` 支持：
- **拉伸模式 `StretchMode`**：`None`、`MinMax`、`PercentClip`（`setPercentClip(percent)`）、`StdDev`（`setStdDevCount(count)`）
- **波段选择 `BandSource`**：`Luminance`、`Red`、`Green`、`Blue`
- **色彩调整**：`setColorRamp(stops)`、`setBrightness(-1..1)`、`setContrast(-1..1)`、`setGamma(gamma)`、`setInvert(bool)`、`setNodata(value, enabled)`、`setOpacity(opacity)`
- **地形衍生图**：`RasterStyle::hillshade(dem, azimuthDeg, altitudeDeg, zFactor = 1.0)`（山体阴影）与 `RasterStyle::flood(dem, waterLevel, waterColor, translucentAbove = false)`（淹没模拟）
- **序列化**：`toJson()` / `fromJson()`

### 5.3 STAC / Sentinel Hub / 时序影像 / Zarr v2

- **`StacClient`**（`maplite/source/ImageryServices.h`）：`searchUrl(apiUrl, bbox, datetimeFrom, datetimeTo, collections, limit = 10)`、`parseSearch(json)`、`assetHref(item, assetKey)`
- **`SentinelHubClient`**：`processUrl()`、`buildProcessBody(bounds, w, h, evalscript, fromISO, toISO, dataType, outputFormat)`、`authHeaders(token)`
- **`TimeSeriesImagery`**：`datedUrl(template, coord, date)`（替换 `{date}`/`{time}`/`{timestamp}`）、`mosaic(images, MosaicMode::Latest | Average)`
- **`ZarrArray`**（`maplite/source/ZarrArray.h`）：轻量 Zarr v2 本地读取器，支持 `.zarray`/`.zattrs`、未压缩多 chunk、dtype `|u1` / `<i2` / `<i4` / `<f4` / `<f8`、`slice(dim, index)` 切片及 `toDataTile()`。

---

## 6. 卷帘、放大镜、Canvas 瓦片与自定义图层

| 方法签名 | 参数说明 |
| :--- | :--- |
| `addCanvasTileLayer(layerId, fn, opacity = 1.0, zIndex = 2)` | `fn`：`std::function<QImage(const TileCoord&, int pixelSize)>` |
| `setCustomLayerRenderer(id, renderer)` | `renderer`：`std::function<void(QPainter&, const QSize&, const MapCamera&)>` |
| `setLayerSwipe(layerId, fraction, orientation = Qt::Vertical)` | `fraction ∈ [0.0, 1.0]`；`Vertical`=左侧显示，`Horizontal`=上方显示 |
| `setLayerViewportClip(layerId, normalizedClip)` | 归一化裁剪矩形 `[0..1]` |
| `setMagnifierEnabled(bool enabled)` | 启停局部放大镜 |
| `setMagnifierOptions(double radiusPx, double zoomFactor)` | 放大镜半径（像素）与放大倍率 |
| `setMagnifierCenter(const QPointF& pixel)` / `magnifierCenter()` | 放大镜中心像素坐标 |
| `setTileGridDebugEnabled(bool enabled)` / `tileGridDebugEnabled()` | 开启/关闭瓦片行列号调试边框 |

---

## 7. 专题可视化图层参数表

### 7.1 `HeatmapLayer`（`maplite/layer/HeatmapLayer.h`）

| 方法（Getter / Setter 配对） | 参数 / 默认值 | 说明 |
| :--- | :--- | :--- |
| `source()` / `setSource(VectorSource*)` | — | 输入点要素源 |
| `radiusPx()` / `setRadiusPx(int px)` | 默认 `30` | 单点核半径（像素） |
| `blur()` / `setBlur(double blur)` | 默认 `0.5` | 边缘模糊度 |
| `maxIntensity()` / `setMaxIntensity(double max)` | 默认 `0.0` | `≤0` 表示自动按当前最大值归一化 |
| `weightProperty()` / `setWeightProperty(const QString&)` | 默认 `"weight"` | 权重属性键名 |
| `weightFunction()` / `setWeightFunction(fn)` | `std::function<double(const Feature&)>` | 自定义权重函数 |
| `gradient()` / `setGradient(stops)` | `QVector<HeatmapGradientStop>` | 位置 `0..1` 色标 |

### 7.2 `WindFieldLayer`（`maplite/layer/WindFieldLayer.h`）

| 方法（Getter / Setter 配对） | 参数 / 默认值 | 说明 |
| :--- | :--- | :--- |
| `hasField()` / `setField(width, height, u, v, extent, projection = "EPSG:3857")` | `u`/`v` 长度须等于 `width * height` | 东/北风分量规则网格 |
| `sampleWind(coord, &outU, &outV)` | 坐标与输出指针 | 双线性采样，越界返回 `false` |
| `density()` / `setDensity(int density)` | 默认 `18` | 流线/箭头采样密度 |
| `lineLengthPx()` / `setLineLengthPx(double px)` | 默认 `42.0` | 流线长度（像素） |
| `arrowSizePx()` / `setArrowSizePx(double px)` | 默认 `8.0` | 箭头尺寸（像素） |
| `setSpeedRange(minSpeed, maxSpeed)` | 默认 `0.0`, `10.0` | 色带映射风速范围 |
| `colorStops()` / `setColorStops(stops)` | `QVector<HeatmapGradientStop>` | 风速色带色标 |
| `showStreamlines()` / `setShowStreamlines(bool)`、`showArrows()` / `setShowArrows(bool)` | 默认 `true` / `true` | 显隐开关 |
| `animationPhase()` / `setAnimationPhase(phase)` / `advanceAnimation(delta)` | 相位与增量 | 动画推进 |
| `animationSpeed()` / `setAnimationSpeed(double speed)` | 默认 `1.0` | 动画速度倍率 |

### 7.3 `GpuPointLayer`（`maplite/layer/GpuPointLayer.h`）

- 点结构体 `maplite::GpuPoint`：`{ Coordinate coord; QColor color; float size; }`
- 方法：`addPoint()`、`addPoints()`、`points()` / `setPoints()`、`clearPoints()`、`pointSize()` / `setPointSize(float)`、`usePointSize()` / `setUsePointSize(bool)`、`color()` / `setColor(QColor)`。
