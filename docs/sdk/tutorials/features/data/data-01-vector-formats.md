---
title: DATA-01：多格式矢量数据读写（9 种格式）
description: 详解 GeoJSON、WKT、WKB、KML、GPX、IGC、OSM XML、TopoJSON 与 MVT v2.1 的读写接口与投影转换选项
---

# DATA-01：多格式矢量数据读写（9 种格式）

- **REQ 编号**：`DATA-01`
- **核心头文件**：`GeoJsonFormat.h`、`WktFormat.h`、`VectorFormats.h`、`MvtFormat.h`

## 1. 完整用法示例

```cpp
// 1. GeoJSON（读 + 写）
maplite::format::GeoJsonFormat geojson;
auto feats = geojson.readFeatures(jsonBytes);
QByteArray outJson = geojson.writeFeatures(feats);

// 2. WKT（读 + 写）
maplite::format::WktFormat wkt;
maplite::format::WktReadOptions wOpt{QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:3857")};
auto geom = wkt.readGeometry(QStringLiteral("POINT(116.4 39.9)"), wOpt);
QString outWkt = geom ? wkt.writeGeometry(*geom) : QString();

// 3. WKB（读要素 + 写几何）
maplite::format::VectorReadOptions opt;
maplite::format::WkbFormat wkb;
auto wkbFeats = wkb.readFeatures(wkbBytes, opt);
QByteArray outWkb = geom ? wkb.writeGeometry(*geom) : QByteArray();

// 4. KML / GPX / IGC / OSM XML / TopoJSON（只读）
auto kmlFeats  = maplite::format::KmlFormat{}.readFeatures(kmlBytes, opt);
auto gpxFeats  = maplite::format::GpxFormat{}.readFeatures(gpxBytes, opt);
auto igcFeats  = maplite::format::IgcFormat{}.readFeatures(igcBytes, opt);
auto osmFeats  = maplite::format::OsmXmlFormat{}.readFeatures(osmBytes, opt);
auto topoFeats = maplite::format::TopoJsonFormat{}.readFeatures(topoBytes, opt);

// 5. MVT v2.1（自动 gzip 解压）
maplite::format::MvtFormat mvt;
auto mvtTile = mvt.readTile(pbfBytes);
QByteArray outPbf = mvt.writeTile(mvtTile, /*gzipCompress=*/true);
```
