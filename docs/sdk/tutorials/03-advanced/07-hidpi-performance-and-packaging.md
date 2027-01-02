---
title: 高级功能 07：HiDPI 优化、性能诊断与跨平台发布
description: 掌握高分屏适配、清晰标签、帧率 HUD、定位/朝向注入、CI 离屏验证及 Windows/Linux/macOS 打包发布
---

# 高级功能 07：HiDPI 优化、性能诊断与跨平台发布

- **阶段**：高级功能
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/qt/FrameRateMonitor.h`、`maplite/qt/QtCompat.h`

---

## 1. HiDPI 显示倍率与屏幕空间清晰标签

```cpp
// Auto 跟随系统 DPR；也可显式指定 100 / 125 / 150 / 200
mapWidget->setDisplayScaleMode(maplite::qt::MapWidget::DisplayScaleMode::Auto);
qreal dpr = mapWidget->effectivePixelRatio(); // 范围 [1.0, 4.0]

// 开启屏幕空间清晰 MVT 文字标签（从位图剥离，改由 QPainter 绘制并避让）
mapWidget->setScreenSpaceLabelsEnabled(true);
```

CARTO Voyager 在显示倍率 ≥ 150% 时会自动请求 `@2x` 高分瓦片，并与 `1x` 隔离缓存；矢量瓦片磁盘缓存保存原始 PBF，切换倍率后自动重新光栅化。

## 2. 帧率监控与渲染调优

```cpp
mapWidget->setFpsDisplayEnabled(true);
double fps = mapWidget->currentFps();
double ms  = mapWidget->currentFrameTimeMs();

// 交互流畅度开关
mapWidget->setTilePreviewEnabled(true);
mapWidget->setTileFadeDurationMs(180);
```

曲线颜色：`≥55 FPS` 绿、`≥30 FPS` 黄、`<30 FPS` 红；空闲暂停 >0.5s 不计入统计。

## 3. 定位与设备朝向注入

```cpp
// 无需 Qt Positioning 模块，直接注入 GPS/北斗与电子罗盘数据
mapWidget->updateGeolocation(116.3974, 39.9093, /*accuracyMeters=*/15.0, /*headingDeg=*/90.0, true);
mapWidget->setDeviceOrientation(45.0);
```

## 4. CI 离屏验证与跨平台打包

```bash
# 运行全部 QtTest 单元测试（自动使用 QT_QPA_PLATFORM=offscreen）
ctest --test-dir build-qt6 --output-on-failure

# 本地复现打包
# Linux (Debian 11 / Ubuntu 20.04 容器)
packaging/linux/build-linux.sh

# macOS (生成自包含 ad-hoc 签名 .app zip)
QT_ROOT=/path/to/qt6 packaging/macos/build-macos.sh

# Windows (MSVC 环境 + Qt 5.15.2)
$env:QT_ROOT = "C:\Qt\5.15.2\msvc2019_64"
.\packaging\windows\build-windows.ps1
```

更多平台要求与 FAQ 见 [跨平台打包与常见问题](../../deployment-and-faq.md)。
