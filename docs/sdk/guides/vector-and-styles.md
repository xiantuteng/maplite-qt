---
title: 矢量数据、格式与符号样式指南
description: 详尽说明 8 种几何类型、9 种矢量格式读写选项、全部符号样式结构体字段、声明式样式表达式、点聚合与要素动画参数
---

# 矢量数据、格式与符号样式指南

## 1. 几何类型（`maplite/geom/Geometry.h`）

全部几何类继承自 `maplite::geom::Geometry`：

| 几何类 | 构造方式 | 专属成员 / 方法 |
| :--- | :--- | :--- |
| `Point` | `Point(x, y)` / `Point(x, y, z)` / `Point::empty()` | `coordinate()`、`setCoordinate()`、`setEmpty()` |
| `LineString` | `LineString(QVector<Coordinate>)` | `coordinates()`、`setCoordinates()`、`append()` |
| `Polygon` | `Polygon(QVector<QVector<Coordinate>> rings)` | `rings[0]` 为外环、`rings[1..]` 为内洞；`closeRings()`、`triangulate()`、`contains(c)` |
| `MultiPoint` | `MultiPoint(QVector<Coordinate>)` | `coordinates()` |
| `MultiLineString` | `MultiLineString(QVector<QVector<Coordinate>>)` | `lines()` |
| `MultiPolygon` | `MultiPolygon(QVector<QVector<QVector<Coordinate>>>)` | `polygons()` |
| `Circle` | `Circle(center, radius)` / `Circle(x, y, radius)` | `center()`、`radius()` |
| `GeometryCollection` | `GeometryCollection(QVector<std::shared_ptr<Geometry>>)` | `geometries()`、`addGeometry()` |

通用虚方法：`type()`、`extent()`、`clone()`、`transform(fromCode, toCode)`、`intersectsExtent(ext)`、`closestPoint(c)`、`isEmpty()`。

---

## 2. 矢量格式读写支持清单

| 格式类 | 头文件 | 读/写 | 参数与能力说明 |
| :--- | :--- | :--- | :--- |
| `GeoJsonFormat` | `maplite/feature/GeoJsonFormat.h` | 读 + 写 | `GeoJsonReadOptions{ dataProjection="EPSG:4326", featureProjection="EPSG:3857" }`；支持 `FeatureCollection`、`Feature` 与 `Geometry` |
| `WktFormat` | `maplite/format/WktFormat.h` | 读 + 写 | `WktReadOptions` / `WktWriteOptions{ dataProjection, featureProjection, includeZ=true }`；支持 Z/ZM、带洞 Polygon、EMPTY |
| `WkbFormat` | `maplite/format/VectorFormats.h` | 读 + 写几何 | 读取支持 Z/M；`writeGeometry()` 输出 2D 小端 WKB（不支持 `Circle`） |
| `KmlFormat` | `maplite/format/VectorFormats.h` | 只读 | 解析 Placemark 点/线/面/多几何及 `name`/`description` 属性 |
| `GpxFormat` | `maplite/format/VectorFormats.h` | 只读 | 解析 `wpt`/`trk`/`rte`，保留时间与高程 |
| `IgcFormat` | `maplite/format/VectorFormats.h` | 只读 | 解析滑翔轨迹 B 记录与 H 头信息 |
| `OsmXmlFormat` | `maplite/format/VectorFormats.h` | 只读 | 解析 `node`/`way` 及 `tags`，闭合 `way` 作为面 |
| `TopoJsonFormat` | `maplite/format/VectorFormats.h` | 只读 | 解析 `arcs`/`transform`/`objects` 各几何类型 |
| `MvtFormat` | `maplite/format/MvtFormat.h` | 读 + 编码 | Mapbox Vector Tile v2.1 Protobuf Wire 解析与 gzip 自动解压 |

> 除 `GeoJsonFormat` 与 `WktFormat` 外，其余文本/XML/二进制格式均使用统一选项结构体 `VectorReadOptions{ dataProjection = "EPSG:4326", featureProjection = "EPSG:3857" }`。当 `featureProjection` 为空时保留原始数据投影坐标。

---

## 3. 符号样式字段参数详表（`maplite/feature/Style.h`）

### 3.1 `Fill`（面填充）

| 字段 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `color` | `QColor` | `(0,0,255,64)` | 纯色填充 |
| `pattern` | `QImage` | 空 | 纹理图案填充 |
| `gradientStops` | `QVector<GradientStop>` | 空 | 渐变色标 `{ offset(0..1), color }`；非空时优先于 `pattern`/`color` |
| `gradientType` | `GradientType` | `Linear` | `Linear`（线性）或 `Radial`（径向） |
| `gradientStart` / `gradientEnd` | `QPointF` | `(0,0)` / `(1,1)` | 归一化 `[0..1]` 渐变起止点 |

### 3.2 `Stroke`（线描边）

| 字段 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `color` | `QColor` | `(0,0,255,200)` | 描边颜色 |
| `width` | `float` | `1.5f` | 线宽（像素） |
| `lineDash` | `QVector<float>` | 空（实线） | 虚线模式（像素长度数组，如 `{12, 6}`） |
| `lineDashOffset` | `float` | `0.0f` | 虚线起始偏移 |
| `lineCap` | `Qt::PenCapStyle` | `Qt::RoundCap` | 线帽样式 |
| `lineJoin` | `Qt::PenJoinStyle` | `Qt::RoundJoin` | 折角连接样式 |
| `miterLimit` | `float` | `10.0f` | 斜接限制 |

### 3.3 `CircleStyle`（圆形点符号）

| 字段 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `radius` | `float` | `6.0f` | 半径（像素） |
| `fill` / `stroke` | `Fill` / `Stroke` | 默认填充/描边 | 圆填充与边框 |
| `displacement` | `QPointF` | `(0,0)` | 屏幕像素偏移 |
| `opacity` | `float` | `1.0f` | 不透明度 |

### 3.4 `RegularShapeStyle`（规则/预置点符号）

- **`shape` 枚举（`RegularShapeType`）**：`Polygon`、`Circle`、`Square`、`Triangle`、`Diamond`、`Pentagon`、`Hexagon`、`Star`、`Cross`、`X`、`Plus`
- **字段**：`points`（默认 `4`）、`radius`（默认 `8.0f`）、`radius2`（内半径，星形使用）、`angle`、`rotation`（弧度）、`rotateWithView`、`displacement`、`opacity`、`scale`、`fill`、`stroke`。

### 3.5 `IconStyle`（图片/图标符号）

| 字段 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `src` / `image` | `QString` / `QImage` | 空 | 支持本地路径、`qrc:`、data URI 或内存 `QImage` |
| `scale` / `opacity` | `float` | `1.0f` | 缩放系数与透明度 |
| `rotation` / `rotateWithView` | `double` / `bool` | `0.0` / `false` | 顺时针旋转弧度 / 是否随视图旋转 |
| `color` | `QColor` | 无效 | 有效时对图标单色着色（保留 Alpha） |
| `anchor` | `QPointF` | `(0.5, 0.5)` | 锚点位置（默认居中；底部图钉常用 `(0.5, 1.0)`） |
| `anchorXUnits` / `anchorYUnits` | `AnchorUnits` | `Fraction` | `Fraction`（比例 `0..1`）或 `Pixels`（像素） |
| `crop` | `QRectF` | 空（整图） | 归一化精灵表裁切区域 `[0..1]` |
| `invert` / `grayscale` | `bool` | `false` | 反色 / 灰度滤镜 |
| `brightness` / `contrast` | `float` | `0.0f` | 亮度 / 对比度调整（`-1.0..1.0`） |

### 3.6 `TextStyle`（文字标注）

| 字段 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `text` | `QString` | `""` | 标注文本 |
| `color` / `fill` | `QColor` / `optional<Fill>` | `Qt::black` | 文字颜色（设置 `fill` 时覆盖 `color`） |
| `stroke` | `optional<Stroke>` | 无 | 文字描边光晕（如白色光晕提高可读性） |
| `fontSize` / `fontFamily` / `bold` / `italic` | — | `12.0f` / `"Sans Serif"` | 字体属性 |
| `backgroundFill` / `backgroundStroke` / `padding` | — | 无 | 气泡背景框与内边距 |
| `offsetX` / `offsetY` / `rotation` / `scale` | — | `0` / `0` / `0` / `1` | 偏移、旋转与缩放 |
| `textAlign` / `textBaseline` | 枚举 | `Center` / `Middle` | 水平与垂直对齐 |
| `placement` | `TextPlacement` | `Point` | `Point`（点标注）或 `LineString`（沿折线排布） |

---

## 4. 声明式样式表达式（`StyleExpression`）

头文件 `maplite/style/StyleExpression.h` 支持 Mapbox/OpenLayers 风格的 JSON 数组表达式：

- **属性/上下文**：`["get","prop"]`、`["has","prop"]`、`["geometry-type"]`、`["zoom"]`、`["resolution"]`
- **比较/逻辑**：`==`、`!=`、`<`、`<=`、`>`、`>=`、`all`、`any`、`!`
- **算术/类型**：`+`、`-`、`*`、`/`、`%`、`concat`、`to-string`、`to-number`、`to-color`
- **控制流/插值**：`case`、`coalesce`、`interpolate`、`step`

```cpp
#include "maplite/style/StyleExpression.h"

QJsonDocument filterDoc = QJsonDocument::fromJson(R"([">=", ["get", "pop"], 500000])");
vectorLayer->setFilter(maplite::style::StyleExpression::makeFilter(filterDoc.array()));
```

---

## 5. `VectorSource`、`ClusterSource` 与 `FeatureAnimator`

| 类 | 核心方法与参数 |
| :--- | :--- |
| `VectorSource` | `addFeature()`、`addFeatures()`、`removeFeature(id)`、`clear()`、`setFeatureStyle(id, style)`、`setFeatureStyles(id, styles)`、`clearFeatureStyle(id)`、`notifyFeatureChanged(id)`、`getFeaturesInExtent(extent)`、`getClosestFeatureToCoordinate(coord)` |
| `ClusterSource` | `source()` / `setSource(VectorSource*)`、`distancePx()` / `setDistancePx(double px = 20.0)`、`minDistancePx()` / `setMinDistancePx(double px = 0.0)`、`updateForResolution(double res)`、`attachToView(View*)`、`memberFeatures(clusterId)`；聚合属性含 `features`（数量）与 `featureIds` |
| `FeatureAnimator` | `FeatureAnimator(source, featureId)`、`source()` / `setSource()`、`featureId()` / `setFeatureId()`、`path()` / `setPath(coords)`、`durationMs()` / `setDurationMs(ms = 1000)`、`loop()` / `setLoop(bool)`、`setEasing(fn)`、`frameCount()` / `setFrameCount(n)`、`frameProperty()` / `setFrameProperty(name = "frame")`、`setUpdateCallback(fn)`、`start()` / `pause()` / `resume()` / `stop()` / `reset()` |
