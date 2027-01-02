---
title: INT-04：定位注入、设备朝向与文件拖放
description: 详解 updateGeolocation、setDeviceOrientation 与 fileDropped/fileDropFailed 信号
---

# INT-04：定位注入、设备朝向与文件拖放

- **REQ 编号**：`INT-04`
- **核心头文件**：`maplite/qt/MapWidget.h`

```cpp
// 无 Qt Positioning 依赖的轻量定位与朝向注入
mapWidget->updateGeolocation(116.3974, 39.9093, /*accuracyMeters=*/20.0, /*headingDeg=*/90.0, true);
mapWidget->setDeviceOrientation(45.0);

// 监听拖放文件加载结果
QObject::connect(mapWidget, &maplite::qt::MapWidget::fileDropped, [](const QString& path) {
    qDebug() << "拖放成功:" << path;
});
```
