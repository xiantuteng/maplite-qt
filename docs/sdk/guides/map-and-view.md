---
title: 地图与视图指南
description: 详尽说明 Map、View、Projection、TileGrid、TileReprojector 的全部方法参数与代码示例
---

# 地图与视图指南

本章详细介绍 `Map`、`View`、投影注册表 `ProjectionRegistry`、瓦片网格 `TileGrid` 以及底图动态重投影 `TileReprojector` 的方法参数与使用示例。

---

## 1. `MapWidget` 视图与导航参数

| 方法签名 | 参数说明 | 约束 / 默认值 |
| :--- | :--- | :--- |
| `ViewMode viewMode() const` / `void setViewMode(ViewMode mode)` | `ViewMode::Mode2D` 或 `ViewMode::Mode3D`；也可用 `mapWidget->map()->view()->mode()` 读取，或监听 `modeChanged(ViewMode)` | 默认 `Mode2D` |
| `void toggleViewMode()` | 在 2D 与 3D 模式间切换 | — |
| `double centerLon() const` / `void setCenterLon(double lon)` | 中心经度（度） | `-180..180` |
| `double centerLat() const` / `void setCenterLat(double lat)` | 中心纬度（度） | Web Mercator 约 `-85.05..85.05` |
| `double zoom() const` / `void setZoom(double z)` | 缩放级别 | `0.0..22.0` |
| `double rotationDeg() const` / `void setRotationDeg(double deg)` | 视图旋转角（度，顺时针） | 任意角度 |
| `double pitchDeg() const` / `void setPitchDeg(double deg)` | 相机俯仰角（度） | 2D 强制 `0°`；3D 为 `0°..75°` |
| `void flyTo(double lon, double lat, double zoom, double pitchDeg = 45.0)` | 立即定位到目标视图 | `pitchDeg` 默认 `45.0` |
| `void flyToAnimated(double lon, double lat, double zoom, double pitchDeg = 45.0, int durationMs = 1500)` | 平滑飞行动画 | `durationMs` 默认 `1500` ms |
| `void stopAnimations()` | 立即停止飞行动画与惯性滑动 | — |
| `void fitExtent(double minLon, double minLat, double maxLon, double maxLat)` | 缩放至指定经纬度包围盒 | WGS84 度 |
| `void zoomAroundPixel(const QPointF& pixel, double zoom)` | 以屏幕像素为锚点缩放 | 保持该像素下地理坐标不动 |
| `void setProjectionCode(const QString& code)` | 切换投影代码（触发动态重投影） | 默认 `"EPSG:3857"` |

---

## 2. `View` 动画、内边距与约束

### 2.1 `View::AnimationOptions` 结构体

| 字段 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `center` | `std::optional<Coordinate>` | 空 | 目标中心坐标（视图投影下）；不填则保持不变 |
| `zoom` | `std::optional<double>` | 空 | 目标缩放级别 |
| `rotationRad` | `std::optional<double>` | 空 | 目标旋转角（**弧度**） |
| `pitchDeg` | `std::optional<double>` | 空 | 目标俯仰角（**度**） |
| `durationMs` | `int` | `300` | 单段动画时长（毫秒） |
| `easing` | `std::function<double(double)>` | 空（smoothstep） | 缓动函数，输入 `[0,1]` 输出 `[0,1]` |

```cpp
maplite::View* view = mapWidget->map()->view();

maplite::View::AnimationOptions seg1;
seg1.center = maplite::proj::fromLonLat(116.3974, 39.9093);
seg1.zoom = 12.0;
seg1.durationMs = 800;

maplite::View::AnimationOptions seg2;
seg2.center = maplite::proj::fromLonLat(121.4737, 31.2304);
seg2.zoom = 11.0;
seg2.rotationRad = 0.25;
seg2.durationMs = 1200;
seg2.easing = [](double t) { return t * t * (3.0 - 2.0 * t); };

view->animateSequence({seg1, seg2});
```

相关信号：`animationStarted()`、`animationStep(double progress)`、`animationFinished()`、`animationCanceled()`、`moveStarted()`、`moveEnded()`。

### 2.2 内边距与约束参数

| 方法签名 | 参数说明 |
| :--- | :--- |
| `Coordinate center() const` / `void setCenter(const Coordinate& center)` | 获取或设置视图中心坐标（当前投影下） |
| `double resolution() const` / `void setResolution(double resolution)` | 获取或设置地面分辨率（地图单位/像素） |
| `double rotation() const` / `void setRotation(double rotationRad)` | 获取或设置视图旋转角（**弧度**） |
| `double pitch() const` / `void setPitch(double pitchDeg)` | 获取或设置俯仰角（2D 强制 `0°`；3D 为 `0°..75°`） |
| `QString projectionCode() const` / `void setProjection(const QString& code)` | 获取或切换投影代码 |
| `bool hasPadding() const` / `void setPadding(double top, double right, double bottom, double left)` | 判断或设置四向内边距（逻辑像素），地图视觉中心对齐非遮挡区域中心 |
| `void setPadding(double all)` | 四向统一内边距 |
| `void clearPadding()` | 清除内边距 |
| `double minZoom() const` / `void setMinZoom(double zoom)` / `double maxZoom() const` / `void setMaxZoom(double zoom)` | 缩放范围限制（默认 `0.0..22.0`） |
| `Extent constrainExtent() const` / `void setConstrainExtent(const Extent& extent)` / `void clearConstrainExtent()` | 限制视图中心可平移范围 |
| `bool constrainResolution() const` / `void setConstrainResolution(bool constrain)` | `true` 时吸附到整数缩放级别对应的瓦片分辨率 |

---

## 3. 内置投影与自定义投影

### 3.1 内置零依赖投影

| 投影代码 | 名称 / 说明 | 单位 | 根瓦片布局 |
| :--- | :--- | :--- | :--- |
| `EPSG:3857` | Web Mercator（默认） | 米 | `1×1` |
| `EPSG:4326` | WGS84 等距经纬度 | 度 | `2×1` |
| `EPSG:3395` | WGS84 椭球世界墨卡托 | 米 | `1×1` |
| `EPSG:32601..32660` | WGS84 UTM 北半球 1–60 带 | 米 | 自定义 |
| `EPSG:32701..32760` | WGS84 UTM 南半球 1–60 带 | 米 | 自定义 |
| `EPSG:8857` | Equal Earth 等积世界投影 | 米 | 世界范围 |
| `ESRI:54009` | Mollweide 摩尔威德投影 | 米 | 世界范围 |

> 若编译时启用了 `MLQT_HAVE_PROJ=1`，`ProjectionRegistry` 还支持通过 PROJ 扩展更多 EPSG 投影。

### 3.2 注册自定义投影（Proj4 子集）

```cpp
QString err;
bool ok = maplite::proj::registerProjectionFromProj4(
    QStringLiteral("CUSTOM:EQE"),
    QStringLiteral("+proj=eqearth +R=6371008.7714"),
    &err);
```

当前支持的 Proj4 投影类型：`+proj=eqearth`、`+proj=moll`、`+proj=merc`、`+proj=longlat` 以及球半径参数 `+R`。

---

## 4. 自定义瓦片网格（`TileGrid`）

```cpp
#include "maplite/core/TileGrid.h"

// 创建自定义 512px 瓦片网格（最大级别 18）
maplite::TileGrid grid512 = maplite::TileGrid::createXYZ(
    maplite::Extent::world3857(), /*maxZoom=*/18, /*tileSize=*/512);

// 或按投影代码创建默认网格
maplite::TileGrid grid4326 = maplite::TileGrid::createForProjection(
    QStringLiteral("EPSG:4326"), /*maxZoom=*/16, /*tileSize=*/256);

// 绑定到数据源
mapWidget->baseMapSource()->setTileGrid(grid512);
```

| 方法 | 参数说明 | 返回值 |
| :--- | :--- | :--- |
| `zoomForResolution(double desired)` | 期望地面分辨率（地图单位/像素） | 不超过该分辨率的最佳层级 |
| `tileExtent(const TileCoord& coord)` | 目标瓦片行列号 `(z, x, y)` | 投影坐标范围 `Extent` |
| `tileRangeForExtent(extent, z, minX, maxX, minY, maxY)` | 范围与层级 `z` | 覆盖该范围的闭区间瓦片索引 |
| `tileCoordForCoord(double x, double y, int z)` | 投影坐标与层级 | 所属瓦片 `TileCoord` |

---

## 5. 坐标转换与要素查询（`Map`）

| 方法签名 | 参数说明 | 返回值 |
| :--- | :--- | :--- |
| `Coordinate getCoordinateFromPixel(const QPointF& pixel) const` | 控件逻辑像素坐标 | 当前视图投影坐标 |
| `QPointF getPixelFromCoordinate(const Coordinate& coord) const` | 当前视图投影坐标 | 控件逻辑像素坐标 |
| `QVector<std::shared_ptr<Feature>> getFeaturesAtPixel(const QPointF& pixel, double tolerancePx = 6.0) const` | 像素坐标、命中容差（像素，默认 `6.0`） | 命中的可见要素（含矢量瓦片） |
| `bool hasFeatureAtPixel(const QPointF& pixel, double tolerancePx = 6.0) const` | 同上 | 是否命中任意要素 |
| `QVector<std::shared_ptr<Feature>> getFeaturesInExtent(const Extent& extent) const` | 视图投影下的范围 | 相交的可见要素列表 |
| `void setViewportSize(int widthPx, int heightPx)` | 设置视口像素宽高（供离屏计算或无控件测试使用） | `void` |
