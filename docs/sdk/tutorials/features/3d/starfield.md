---
title: STARFIELD：3D 星空背景与天体交互
description: 详解 setStarFieldEnabled、setStarFieldInteractive、celestialHovered/celestialClicked 与真实截图
---

# STARFIELD：3D 星空背景与天体交互

- **核心头文件**：`maplite/qt/MapWidget.h`
- **效果截图**：

![3D 星空背景渲染效果](../../images/starfield_3d.png)

```cpp
mapWidget->setStarFieldEnabled(true);
mapWidget->setStarFieldInteractive(true);
QObject::connect(mapWidget, &maplite::qt::MapWidget::celestialClicked,
                 [](const QString& id, const QString& name, const QString& info) {
                     qDebug() << id << name << info;
                 });
```
