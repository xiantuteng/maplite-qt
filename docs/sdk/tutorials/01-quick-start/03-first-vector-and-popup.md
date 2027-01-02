---
title: 快速入门 03：添加首个点线面要素与点击弹窗
description: 创建 VectorSource 与 VectorLayer，添加点线面要素，响应点击拾取并弹出地理坐标 Overlay
---

# 快速入门 03：添加首个点线面要素与点击弹窗

- **阶段**：快速入门
- **预计耗时**：15 分钟

---

## 1. 创建矢量源与矢量图层

```cpp
#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/source/VectorSource.h"

auto* source = new maplite::source::VectorSource(mapWidget);
auto layer = std::make_shared<maplite::layer::VectorLayer>();
layer->setId(QStringLiteral("quickstart-vector"));
layer->setName(QStringLiteral("入门矢量层"));
layer->setZIndex(10);
layer->setSource(source);
mapWidget->map()->addLayer(layer);
```

## 2. 添加点、线、面要素

> **注意**：`MapWidget` 默认视图投影为 `EPSG:3857`，添加经纬度坐标前须调用 `maplite::proj::fromLonLat(lon, lat)` 转换。

```cpp
using maplite::proj::fromLonLat;

// 点要素（圆形符号）
auto pt = std::make_shared<maplite::Feature>(
    QStringLiteral("station-1"),
    std::make_shared<maplite::geom::Point>(fromLonLat(116.3974, 39.9093)));
pt->properties().insert(QStringLiteral("name"), QStringLiteral("中心监测站"));

maplite::style::Style ptStyle;
ptStyle.fill.reset();
ptStyle.stroke.reset();
maplite::style::CircleStyle circle;
circle.radius = 10.0f;
circle.fill = maplite::style::Fill{QColor(33, 150, 243, 230)};
circle.stroke = maplite::style::Stroke{Qt::white, 2.5f};
ptStyle.circle = circle;
pt->setStyle(ptStyle);
source->addFeature(pt);

// 线要素
auto line = std::make_shared<maplite::Feature>(
    QStringLiteral("route-1"),
    std::make_shared<maplite::geom::LineString>(QVector<maplite::Coordinate>{
        fromLonLat(116.35, 39.89),
        fromLonLat(116.40, 39.91),
        fromLonLat(116.45, 39.90),
    }));
source->addFeature(line);

// 面要素（首尾闭合）
auto poly = std::make_shared<maplite::Feature>(
    QStringLiteral("zone-1"),
    std::make_shared<maplite::geom::Polygon>(QVector<QVector<maplite::Coordinate>>{{
        fromLonLat(116.37, 39.87),
        fromLonLat(116.43, 39.87),
        fromLonLat(116.43, 39.89),
        fromLonLat(116.37, 39.89),
        fromLonLat(116.37, 39.87),
    }}));
source->addFeature(poly);
```

## 3. 响应要素点击并弹出 `Overlay`

```cpp
QObject::connect(mapWidget, &maplite::qt::MapWidget::featureClicked,
                 mapWidget, [mapWidget, source](const QString& featureId) {
                     auto f = source->featureById(featureId);
                     if (!f || !f->geometry()) {
                         return;
                     }
                     const QString name = f->property(QStringLiteral("name"), featureId).toString();
                     auto* popup = new QLabel(QStringLiteral("<b>%1</b><br/>ID: %2").arg(name, featureId));
                     popup->setStyleSheet(QStringLiteral(
                         "QLabel { background: #fff; border: 1px solid #1976D2; "
                         "border-radius: 6px; padding: 6px 10px; }"));
                     mapWidget->showOverlayPopup(
                         QStringLiteral("feature-popup"),
                         popup,
                         f->geometry()->extent().center(),
                         maplite::OverlayPositioning::BottomCenter,
                         QPointF(0, -14));
                 });
```

## 4. 验收要点

- 地图上同时显示蓝白圆点、折线与半透明多边形；
- 单击要素时在对应地理坐标上方弹出气泡，平移/缩放时气泡自动跟随。

恭喜完成快速入门！下一步进入 [第二阶段：基础功能 01 — 投影坐标变换与底图动态重投影](../02-basic/01-projection-and-reprojection.md)。
