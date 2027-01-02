---
title: API 速查手册
description: MapLiteQt SDK v0.3.1 核心类、头文件、属性、方法、信号与枚举速查表
---

# API 速查手册

> 所有类均位于 `maplite` 及其子命名空间（`qt`、`layer`、`source`、`geom`、`format`、`style`、`proj`、`render`）下。
> 各功能点的完整参数表、默认值、支持格式与代码示例请查看对应指南：[地图与视图](./guides/map-and-view.md) · [图层与数据源](./guides/layers-and-sources.md) · [矢量数据与样式](./guides/vector-and-styles.md) · [交互/控件/浮层](./guides/interactions-controls-overlays.md) · [三维地形/模型/3D Tiles](./guides/3d-terrain-tiles.md) · [导出与性能](./guides/export-state-performance.md)。

---

## 1. Qt 绑定层（`maplite::qt`）

### `MapWidget` — `include/maplite/qt/MapWidget.h`

继承自 `QOpenGLWidget`。

| 分类 | 核心接口 |
| :--- | :--- |
| **Q_PROPERTY** | `viewMode`、`centerLon`、`centerLat`、`zoom`、`rotationDeg`、`pitchDeg`、`verticalExaggeration`、`tilePreviewEnabled`、`inertiaEnabled`、`displayScalePercent`、`screenSpaceLabelsEnabled`、`scaleLineEnabled`、`fpsDisplayEnabled` |
| **视图与导航槽** | `toggleViewMode()`、`zoomIn()`、`zoomOut()`、`flyTo(lon, lat, zoom, pitchDeg)`、`flyToAnimated(lon, lat, zoom, pitchDeg, durationMs)`、`stopAnimations()`、`fitExtent(minLon, minLat, maxLon, maxLat)`、`zoomAroundPixel(pixel, zoom)`、`setProjectionCode(code)` |
| **图层与底图** | `setBaseMapPreset(preset)`、`addImageLayer(...)`、`addImageFileLayer(...)`、`addWmsLayer(url, params, opacity, layerId)`、`addCanvasTileLayer(id, fn, opacity, zIndex)`、`setCustomLayerRenderer(id, fn)`、`setLayerSwipe(id, fraction, orientation)`、`setLayerViewportClip(...)`、`setLayerClipGeometry(...)`、`setLayerExtentLimit(...)`、`clearLayerClipping(id)`、`setMagnifierEnabled(bool)` |
| **三维与数据** | `loadTerrainFile(path)`、`clearTerrain()`、`setOnlineTerrainEnabled(bool)`、`setOnlineTerrainUrlTemplate(tpl)`、`loadModelFile(path, lon, lat)`、`removeModel(id)`、`loadGeoJsonFile(path)`、`load3DTiles(urlOrPath, anchorLon, anchorLat, headers)`、`clear3DTiles()`、`tile3DSource()`、`setStarFieldEnabled(bool)`、`setStarFieldInteractive(bool)` |
| **控件与浮层** | `addControlWidget(...)`、`addScaleLineControl(...)`、`addZoomSliderControl(...)`、`addRotateControl(...)`、`addMousePositionControl(...)`、`addAttributionControl(...)`、`addLegendControl(...)`、`addOverviewMapControl(...)`、`addFullscreenControl(...)`、`addOverlayWidget(...)`、`showOverlayPopup(...)`、`showOverlayTooltip(...)` |
| **导出与状态** | `renderToImage(...)`、`exportImage(...)`、`exportPdf(...)`、`exportImageAtScale(...)`、`groundResolutionForScale(...)`、`saveState()`、`restoreState(...)`、`stateToUrlQuery()`、`restoreFromUrlQuery(...)`、`addBookmark(name)`、`gotoBookmark(name)`、`saveBookmarks(path)`、`loadBookmarks(path)` |
| **主要信号** | `viewChanged()`、`modeChanged(ViewMode)`、`cursorGeoMoved(lon, lat, elev)`、`mapClicked(lon, lat, elev)`、`featureClicked(id)`、`modelClicked(id)`、`terrainLoaded(path)`、`modelLoaded(id, path)`、`tiles3DLoaded(url, count)`、`tiles3DLoadFailed(error)`、`tiles3DClicked(layerId, tileId, lon, lat, elev)`、`flyFinished()`、`renderComplete()`、`fileDropped(path)`、`celestialClicked(id, name, info)` |

### 其他 Qt 组件

| 类 | 头文件 | 说明 |
| :--- | :--- | :--- |
| `LayerListModel` | `maplite/qt/LayerListModel.h` | `QAbstractListModel`，绑定 `Map*`，支持 `moveLayerUp(row)` / `moveLayerDown(row)` / `refresh()` |
| `MapSyncGroup` | `maplite/qt/MapSyncGroup.h` | 多地图联动组：`addMap()`、`removeMap()`、`setSyncRotation()`、`setSyncPitch()`、`setSyncProjection()` |
| `FrameRateMonitor` | `maplite/qt/FrameRateMonitor.h` | 平滑 FPS、帧耗时与 120 帧历史采样 |
| `QtCompat` | `maplite/qt/QtCompat.h` | Qt 5.15 / Qt 6 API 桥接（`configureHighDpi()`、`getGL33Functions()`、`mousePos()`、`wheelPos()`、`flipVertical()`） |

---

## 2. 核心层（`maplite` / `maplite::proj`）

| 类 / 函数 | 头文件 | 说明 |
| :--- | :--- | :--- |
| `Map` | `maplite/core/Map.h` | `view()`、`addLayer()`、`removeLayer()`、`layerById()`、`layersByZIndex()`、`addOverlay()`、`addInteraction()`、`addControl()`、`getCoordinateFromPixel()`、`getPixelFromCoordinate()`、`getFeaturesAtPixel()`、`getFeaturesInExtent()` |
| `View` | `maplite/core/View.h` | `center`、`zoom`、`resolution`、`rotation`、`pitch`、`mode`、`projectionCode`、`setPadding()`、`fitExtent()`、`animateTo()`、`animateSequence()`、`setMinZoom()`/`setMaxZoom()`、`setConstrainExtent()`、`setConstrainResolution()` |
| `Overlay` | `maplite/core/Overlay.h` | `position`、`offset`、`positioning`（9 种锚点）、`computeScreenPosition()` |
| `ProjectionRegistry` | `maplite/core/Projection.h` | `fromLonLat()`、`toLonLat()`、`transform()`、`transformExtent()`、`registerProjectionFromProj4()` |
| `ViewMode` | `maplite/core/Types.h` | `Mode2D`、`Mode3D` |
| `LayerType` | `maplite/core/Types.h` | `Tile`、`Vector`、`VectorTile`、`Terrain`、`Model3D`、`LayerGroup`、`Tile3D`、`Heatmap`、`WindField`、`GpuPoint` |
| `GeometryType` | `maplite/core/Types.h` | `Point`、`LineString`、`Polygon`、`MultiPoint`、`MultiLineString`、`MultiPolygon`、`GeometryCollection`、`Circle` |
| `TerrainRenderMode` | `maplite/core/Types.h` | `ImageryDrape`、`Hypsometric`、`Hillshade` |

---

## 3. 图层与数据源（`maplite::layer` / `maplite::source`）

| 类 | 头文件 | 关键方法 |
| :--- | :--- | :--- |
| `BaseLayer` | `maplite/layer/BaseLayer.h` | `setId()`、`setName()`、`setVisible()`、`setOpacity()`、`setZIndex()`、`setMinZoom()`/`setMaxZoom()`、`setClipGeometry()`、`setExtentLimit()`、`setViewportClip()` |
| `TileLayer` | `maplite/layer/BaseLayer.h` | `setTileSource()`、`setSource(XYZTileSource*)` |
| `VectorLayer` | `maplite/layer/BaseLayer.h` | `setSource()`、`setStyle()`、`setStyles()`、`setStyleFunction()`、`setMultiStyleFunction()`、`setFilter()`、`setCustomHitTest()`、`setCustomFeatureRenderer()` |
| `VectorTileLayer` | `maplite/layer/BaseLayer.h` | `setSource()`、`setMapboxStyle()`、`setMapboxStyleJson()`、`setStyleFunction()`、`setFilter()` |
| `LayerGroup` | `maplite/layer/BaseLayer.h` | `addLayer()`、`removeLayer()`、`effectiveVisible()`、`effectiveOpacity()` |
| `Tile3DLayer` | `maplite/layer/BaseLayer.h` | `setSource()`、`setAnchor()`、`setUseGlobePlacement()`、`setMaxScreenSpaceError()`、`setMaxVisibleTiles()`、`setPointSize()`、`setMemoryBudgetMB()` |
| `HeatmapLayer` | `maplite/layer/HeatmapLayer.h` | `setSource()`、`setRadiusPx()`、`setBlur()`、`setMaxIntensity()`、`setWeightProperty()`、`setGradient()` |
| `WindFieldLayer` | `maplite/layer/WindFieldLayer.h` | `setField()`、`sampleWind()`、`setDensity()`、`setSpeedRange()`、`setShowStreamlines()`、`setShowArrows()`、`advanceAnimation()` |
| `GpuPointLayer` | `maplite/layer/GpuPointLayer.h` | `addPoint()`、`setPoints()`、`setPointSize()`、`setColor()` |
| `XYZTileSource` | `maplite/source/XYZTileSource.h` | `setPreset()`、`setUrlTemplate()`、`setApiKey()`、`setStyleJson()`、`setOfflineMode()`、`setRetryBackoff()`、`setDiskCacheEnabled()`、`preloadExtent()` |
| `VectorSource` | `maplite/source/VectorSource.h` | `addFeature()`、`addFeatures()`、`removeFeature()`、`setFeatureStyle()`、`setFeatureStyles()`、`clearFeatureStyle()`、`getFeaturesInExtent()` |
| `ClusterSource` | `maplite/source/ClusterSource.h` | `setSource()`、`setDistancePx()`、`setMinDistancePx()`、`attachToView()`、`memberFeatures()` |
| `OfflineDirectoryTileSource` | `maplite/source/OfflineDirectoryTileSource.h` | `open(dir, pathTemplate, projectionCode)`、`getTile()`、`dataExtent()` |
| `MBTilesTileSource` | `maplite/source/MBTilesTileSource.h` | `open()`、`openForWrite()`、`isVector()`、`getRasterTile()`、`getRawTile()` |
| `TileWMSSource` | `maplite/source/TileWMSSource.h` | `setUrl()`、`setParams()`、`getTileUrl()`、`getGetMapUrl()`、`parseCapabilities()` |
| `TileWMTSSource` | `maplite/source/TileWMTSSource.h` | `loadCapabilitiesXml()`、`getKvpTileUrl()`、`getRestTileUrl()`、`tileGridFor()` |
| `TerrainSource` | `maplite/source/TerrainSource.h` | `AsciiGridTerrainSource`、`HeightmapTerrainSource`、`ProceduralTerrainSource`、`OnlineTerrainSource`、`GdalTerrainSource` |

---

## 4. 交互与动画（`maplite`）

- `SelectInteraction`、`HoverInteraction`、`BoxSelectInteraction`、`DrawInteraction`、`ModifyInteraction`、`TranslateInteraction`、`MeasureInteraction` — `include/maplite/interaction/Interaction.h`
- `FeatureAnimator` — `include/maplite/interaction/FeatureAnimation.h`
- `Control`、`ScaleLineControl`、`ControlPosition` — `include/maplite/control/Control.h`
