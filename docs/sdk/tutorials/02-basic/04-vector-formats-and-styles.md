---
title: 基础功能 04：矢量几何、多格式读写与符号样式
description: 全面演示 8 种几何类型、9 种矢量格式读写、全部点线面注记符号、多样式叠加与运行时样式更新
---

# 基础功能 04：矢量几何、多格式读写与符号样式

- **阶段**：基础功能
- **核心头文件**：`maplite/geom/Geometry.h`、`maplite/feature/GeoJsonFormat.h`、`maplite/format/WktFormat.h`、`maplite/format/VectorFormats.h`、`maplite/feature/Style.h`
- **对应示例**：`examples/02_vector_styles/main.cpp`

---

## 1. 效果截图

![矢量符号样式渲染效果](../images/vector_styles.png)

> 图中展示了 `CircleStyle`、`RegularShapeStyle::Star`、虚线 `Stroke`、线性渐变 `Fill` 以及带白色描边光晕的 `TextStyle`。

## 2. 读写 9 种矢量格式（统一投影转换选项）

```cpp
#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/format/WktFormat.h"
#include "maplite/format/VectorFormats.h"
#include "maplite/format/MvtFormat.h"

// 1. GeoJSON（读 + 写）
maplite::format::GeoJsonFormat geojson;
auto feats = geojson.readFeatures(jsonBytes); // 默认 EPSG:4326 -> EPSG:3857
QByteArray outGeoJson = geojson.writeFeatures(feats);

// 2. WKT（读 + 写，支持 Z/ZM、EMPTY、带洞 Polygon）
maplite::format::WktFormat wkt;
maplite::format::WktReadOptions wktOpt;
wktOpt.dataProjection = QStringLiteral("EPSG:4326");
wktOpt.featureProjection = QStringLiteral("EPSG:3857");
auto geom = wkt.readGeometry(QStringLiteral("POLYGON((116 39,117 39,117 40,116 40,116 39))"), wktOpt);
QString outWkt = geom ? wkt.writeGeometry(*geom) : QString();

// 3. WKB（读要素 + 写 2D 小端几何）
maplite::format::VectorReadOptions opt;
maplite::format::WkbFormat wkb;
auto wkbFeats = wkb.readFeatures(wkbBytes, opt);
QByteArray outWkb = geom ? wkb.writeGeometry(*geom) : QByteArray();

// 4. KML / GPX / IGC / OSM XML / TopoJSON（只读）
auto kmlFeats  = maplite::format::KmlFormat{}.readFeatures(kmlBytes, opt);
auto gpxFeats  = maplite::format::GpxFormat{}.readFeatures(gpxBytes, opt);
auto igcFeats  = maplite::format::IgcFormat{}.readFeatures(igcBytes, opt);
auto osmFeats  = maplite::format::OsmXmlFormat{}.readFeatures(osmXmlBytes, opt);
auto topoFeats = maplite::format::TopoJsonFormat{}.readFeatures(topoJsonBytes, opt);

// 5. MVT v2.1 矢量瓦片（自动识别 gzip 解压，支持 readTile / writeTile / readFeatures）
maplite::format::MvtFormat mvt;
maplite::format::MvtTile mvtTile = mvt.readTile(pbfBytes);
QByteArray outPbf = mvt.writeTile(mvtTile, /*gzipCompress=*/true);
```

## 2. 丰富符号样式配置

```cpp
// 星形符号 + 白色描边光晕注记
maplite::style::Style starStyle;
starStyle.fill.reset();
starStyle.stroke.reset();

maplite::style::RegularShapeStyle rs;
rs.shape = maplite::style::RegularShapeType::Star;
rs.radius = 15.0f;
rs.radius2 = 6.5f;
rs.fill = maplite::style::Fill{QColor(255, 193, 7, 240)};
rs.stroke = maplite::style::Stroke{QColor(183, 28, 28), 2.0f};
starStyle.regularShape = rs;

maplite::style::TextStyle txt;
txt.text = QStringLiteral("重点目标");
txt.fontSize = 13.0f;
txt.bold = true;
txt.offsetY = -24.0;
txt.fill = maplite::style::Fill{QColor(60, 20, 10)};
txt.stroke = maplite::style::Stroke{Qt::white, 3.0f};
starStyle.text = txt;

// 图标符号（支持本地文件、qrc、data URI、QImage、裁切与滤镜）
maplite::style::IconStyle icon;
icon.src = QStringLiteral("assets/vector/marker_pin.png");
icon.anchor = QPointF(0.5, 1.0);
icon.scale = 0.8f;
icon.grayscale = false;
icon.brightness = 0.1f;

// 虚线 + 渐变填充
maplite::style::Stroke dashed{QColor(233, 30, 99), 3.5f, {12.0f, 6.0f}};
maplite::style::Fill gradFill;
gradFill.gradientType = maplite::style::Fill::GradientType::Linear;
gradFill.gradientStops = {{0.0, QColor(76, 175, 80, 120)}, {1.0, QColor(0, 150, 136, 180)}};
```

## 3. 多样式叠加、样式函数与运行时修改

> **样式解析优先级**（见 `src/layer/BaseLayer.cpp`）：要素级 `setStyles()` / `setStyle()` → 图层级 `setMultiStyleFunction()` / `setStyleFunction()` → 图层级静态 `setStyles()` / `setStyle()`。若同时设置了 `setStyleFunction()`，它会覆盖静态 `setStyles()`；如需恢复静态列表，可调用 `vectorLayer->setStyleFunction({})`。

### 方式 A：静态多样式叠加

```cpp
// 多样式叠加（类似 OpenLayers Style[]）
vectorLayer->setStyles({outerStrokeStyle, innerStrokeStyle});
```

### 方式 B：动态样式函数（独立使用）

```cpp
// 按要素属性与分辨率动态计算样式
vectorLayer->setStyleFunction([](const maplite::Feature& f, double resolution) {
    Q_UNUSED(resolution);
    const bool alert = f.property(QStringLiteral("alert")).toBool();
    maplite::style::Style s;
    s.stroke = maplite::style::Stroke{alert ? Qt::red : Qt::blue, alert ? 3.5f : 2.0f};
    return s;
});
```

### 运行时修改单个要素样式

```cpp
// 运行时高亮单个要素（例如在“高亮”按钮槽中调用）并自动重绘
vectorSource->setFeatureStyle(QStringLiteral("pt-circle"), highlightStyle);
```

### 恢复默认样式（例如在“恢复”按钮槽中独立调用）

```cpp
// 清除单要素自定义样式，恢复使用图层样式
vectorSource->clearFeatureStyle(QStringLiteral("pt-circle"));
```

## 4. 验收要点

- 点、线、面、圆、带洞多边形均按预期符号渲染；
- 修改 `setFeatureStyle()` 后无需手动重建图层即可立即刷新画面。
