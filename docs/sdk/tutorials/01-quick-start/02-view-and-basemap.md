---
title: 快速入门 02：视图控制、底图切换与飞行定位
description: 掌握 viewMode 读取与切换、底图预设、平滑飞行动画、范围缩放与状态栏光标经纬度显示
---

# 快速入门 02：视图控制、底图切换与飞行定位

- **阶段**：快速入门
- **预计耗时**：10 分钟
- **对应示例**：`examples/01_quickstart/main.cpp`

---

## 1. 读取与切换视图状态（Getter / Setter 配对）

```cpp
// 读取当前视图状态
maplite::ViewMode mode = mapWidget->viewMode(); // 或 mapWidget->map()->view()->mode()
double lon = mapWidget->centerLon();
double lat = mapWidget->centerLat();
double z = mapWidget->zoom();
double rot = mapWidget->rotationDeg();
double pitch = mapWidget->pitchDeg();

// 修改视图状态
mapWidget->setViewMode(maplite::ViewMode::Mode3D);
mapWidget->setCenterLon(121.4737);
mapWidget->setCenterLat(31.2304);
mapWidget->setZoom(12.0);
mapWidget->setPitchDeg(45.0);
```

也可以用 `maplite::viewModeToString(mode)` 将 `ViewMode` 转换为 `"2D"` 或 `"3D"`。

---

## 2. 切换底图预设与飞行动画

```cpp
// 切换为 Esri 影像底图（若无网络自动降级为程序化离线网格）
mapWidget->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::EsriWorldImagery));

// 立即跳转
mapWidget->flyTo(116.3974, 39.9093, 12.0, 0.0);

// 1200ms 平滑飞行动画
mapWidget->flyToAnimated(121.4737, 31.2304, 12.0, 35.0, 1200);

// 按经纬度范围自动适配（minLon, minLat, maxLon, maxLat）
mapWidget->fitExtent(116.20, 39.80, 116.60, 40.05);

// 停止正在执行的飞行/惯性动画
mapWidget->stopAnimations();
```

---

## 3. 监听光标移动、点击与模式切换

```cpp
QObject::connect(mapWidget, &maplite::qt::MapWidget::cursorGeoMoved,
                 statusBar, [statusBar, mapWidget](double lon, double lat, double elev) {
                     statusBar->showMessage(
                         QStringLiteral("经度: %1  纬度: %2  高程: %3 m  缩放: %4  模式: %5")
                             .arg(lon, 0, 'f', 5)
                             .arg(lat, 0, 'f', 5)
                             .arg(elev, 0, 'f', 1)
                             .arg(mapWidget->zoom(), 0, 'f', 2)
                             .arg(maplite::viewModeToString(mapWidget->viewMode())));
                 });

QObject::connect(mapWidget, &maplite::qt::MapWidget::modeChanged,
                 [](maplite::ViewMode newMode) {
                     qDebug() << "模式已切换为:" << maplite::viewModeToString(newMode);
                 });
```

## 4. 验收要点

- 点击底图下拉框能切换 OSM / Esri / ArcGIS / OfflineGrid；
- 飞行动画平滑过渡，`flyFinished()` 在结束时触发；
- 状态栏实时刷新经纬度、高程、缩放级别与当前 2D/3D 模式。

下一步：[快速入门 03：添加首个点线面要素与点击弹窗](./03-first-vector-and-popup.md)。
