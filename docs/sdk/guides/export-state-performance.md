---
title: 导出、状态持久化与性能调优
description: 详尽列出地图导出、状态序列化/URL/书签、HiDPI 倍率、帧率 HUD、定位注入的全部参数与调优建议
---

# 导出、状态持久化与性能调优

## 1. 地图导出方法参数表

| 方法签名 | 参数说明 | 返回值 |
| :--- | :--- | :--- |
| `QImage renderToImage(const QSize& logicalSize = QSize(), double pixelRatio = 1.0, bool includeControls = false)` | `logicalSize`：逻辑像素尺寸（空=当前视口）；`pixelRatio`：输出像素倍率；`includeControls`：是否叠加内置控件 | `QImage` |
| `bool exportImage(const QString& path, const QSize& logicalSize = QSize(), double pixelRatio = 1.0, bool includeControls = false)` | 按文件扩展名保存为 PNG/JPEG 等格式 | 成功返回 `true` |
| `bool exportPdf(const QString& path, const QSizeF& pageSizeMm = QSizeF(210.0, 297.0))` | 按毫米页面尺寸（默认 A4）与 150 DPI 渲染并写入 PDF | 成功返回 `true` |
| `bool exportImageAtScale(const QString& path, double scaleDenominator, double dpi, const Extent& extent = Extent::empty(), bool includeControls = false)` | 按比例尺分母（如 `50000`）和 DPI 出图；`extent` 为空时使用当前视口范围 | 成功返回 `true` |
| `static double groundResolutionForScale(double scaleDenominator, double dpi)` | 计算公式：`scaleDenominator × 0.0254 / dpi` | 地面分辨率（米/像素） |

---

## 2. 状态持久化、URL 分享与书签

| 方法签名 | 参数说明 | 返回值 |
| :--- | :--- | :--- |
| `QJsonObject saveState() const` | 导出当前视图、投影及状态 JSON | `QJsonObject` |
| `bool restoreState(const QJsonObject& state, QString* error = nullptr)` | 恢复 JSON 状态，失败时写入 `error` | `bool` |
| `QString stateToUrlQuery() const` | 序列化为 URL 查询参数串 | `QString` |
| `bool restoreFromUrlQuery(const QString& query, QString* error = nullptr)` | 从 URL 查询串恢复视图状态 | `bool` |
| `bool addBookmark(const QString& name)` | 保存当前视角为命名书签 | `bool` |
| `bool gotoBookmark(const QString& name)` | 跳转到指定书签 | `bool` |
| `bool removeBookmark(const QString& name)` | 删除指定书签 | `bool` |
| `QStringList bookmarks() const` | 获取全部书签名称列表 | `QStringList` |
| `bool saveBookmarks(const QString& path) const` | 持久化书签到 JSON 文件 | `bool` |
| `bool loadBookmarks(const QString& path, QString* error = nullptr)` | 从 JSON 文件加载书签 | `bool` |

---

## 3. HiDPI 显示与帧率 HUD 参数

| 方法签名（Getter / Setter 配对） | 合法值 / 默认值 | 说明 |
| :--- | :--- | :--- |
| `displayScaleMode()` / `setDisplayScaleMode(DisplayScaleMode mode)` | `Auto(0)`、`Percent100`、`Percent125`、`Percent150`、`Percent200` | 显示倍率模式（影响 MVT/@2x 瓦片与标签尺寸） |
| `displayScalePercent()` / `setDisplayScalePercent(int percent)` | `0` / `100` / `125` / `150` / `200` | 百分比快捷设置 |
| `effectivePixelRatio()` | 只读，范围 `[1.0, 4.0]` | `devicePixelRatio × userDisplayScale` |
| `screenSpaceLabelsEnabled()` / `setScreenSpaceLabelsEnabled(bool)` | 默认 `true` | 是否在屏幕空间绘制清晰 MVT 标签 |
| `scaleLineEnabled()` / `setScaleLineEnabled(bool)` | 默认 `false` | 是否启用比例尺 HUD 绘制 |
| `fpsDisplayEnabled()` / `setFpsDisplayEnabled(bool)` | 默认 `true` | 开关右上角帧率 HUD（FPS + ms + 120 帧曲线） |
| `currentFps()` / `currentFrameTimeMs()` | 只读 | 平滑 FPS 与帧耗时（ms） |
| `tilePreviewEnabled()` / `setTilePreviewEnabled(bool)` | 默认 `true` | 缩放/拖拽期间保留父级瓦片占位 |
| `tileFadeDurationMs()` / `setTileFadeDurationMs(int ms)` | 毫秒 | 瓦片淡入动画时长 |
| `diskCacheEnabled()` / `setDiskCacheEnabled(bool)` | 默认 `true` | 是否启用底图本地磁盘缓存 |
| `tileCacheDirectory()` / `setTileCacheDirectory(const QString& dir)` | 空=默认目录 | 自定义瓦片缓存目录 |

---

## 4. 定位与设备朝向注入

```cpp
void MapWidget::updateGeolocation(double lonDeg, double latDeg,
                                  double accuracyMeters = 0.0,
                                  double headingDeg = 0.0,
                                  bool visible = true);
void MapWidget::setDeviceOrientation(double headingDeg);
```

不依赖 `Qt Positioning`，便于业务侧接入 GPS、北斗、串口或仿真传感器数据。

---

## 5. 性能调优建议

| 场景 | 推荐做法 |
| :--- | :--- |
| 高分屏 / Retina | 使用 `DisplayScaleMode::Auto` + `setScreenSpaceLabelsEnabled(true)`，自动按 `max(64, 256 / r²)` 调节纹理预算 |
| 弱网 / 离线 | 开启磁盘缓存 `setDiskCacheEnabled(true)` 并设定独立缓存目录 `setTileCacheDirectory(dir)` |
| 海量点（> 1 万） | 使用 `GpuPointLayer`（OpenGL 批量点精灵）或 `ClusterSource`（视口聚簇） |
| 3D Tiles 密集城区 | 调整 `Tile3DLayer::setMaxScreenSpaceError(16..24)` 与 `setMemoryBudgetMB(256..512)` |
| CI / 无头验证 | 使用 `QT_QPA_PLATFORM=offscreen` 运行测试与导出验证 |
