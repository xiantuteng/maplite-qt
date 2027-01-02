---
title: 高级功能 04：栅格样式、山体阴影、STAC 与 Zarr 数据立方
description: 实战 ImageTileSource、RasterStyle（拉伸/波段/山体阴影/淹没）、STAC/Sentinel Hub/时序影像镶嵌与 Zarr v2 读取
---

# 高级功能 04：栅格样式、山体阴影、STAC 与 Zarr 数据立方

- **阶段**：高级功能
- **核心头文件**：`ImageTileSource.h`、`RasterStyle.h`、`ImageryServices.h`、`ZarrArray.h`

---

## 1. 配准单幅影像图层

```cpp
QString layerId = mapWidget->addImageFileLayer(
    QStringLiteral("overlay.png"),
    maplite::Extent{116.0, 39.5, 117.0, 40.5},
    QStringLiteral("EPSG:4326"),
    /*opacity=*/0.75);
```

`ImageTileSource` 会自动将源投影影像重采样到 `EPSG:3857` 瓦片网格，参与图层栈、卷帘与导出。

## 2. 栅格样式、山体阴影与淹没模拟（`RasterStyle`）

![RasterStyle 山体阴影与淹没模拟效果](../images/raster_hillshade.png)

```cpp
#include "maplite/style/RasterStyle.h"

maplite::style::RasterStyle style;
style.setStretchMode(maplite::style::RasterStyle::StretchMode::PercentClip);
style.setPercentClip(2.0);
style.setBandSource(maplite::style::RasterStyle::BandSource::Luminance);
style.setColorRamp({
    {0.0,   QColor(30, 60, 140)},
    {128.0, QColor(80, 180, 90)},
    {255.0, QColor(240, 240, 230)},
});
style.setNodata(0.0, true);
QImage colored = style.apply(sourceImage);

// 序列化保存 / 恢复
QJsonObject json = style.toJson();
auto restored = maplite::style::RasterStyle::fromJson(json);

// 衍生分析：山体阴影 & 海平面淹没模拟（输入 maplite::style::DataTile）
QImage shade = maplite::style::RasterStyle::hillshade(demTile, /*azimuthDeg=*/315.0, /*altitudeDeg=*/45.0, /*zFactor=*/1.5);
QImage flood = maplite::style::RasterStyle::flood(demTile, /*waterLevel=*/120.0, QColor(0, 120, 255, 170), false);

// RasterOps 栅格运算与等高线提取
auto noisy = maplite::style::RasterOps::fractal(128, 128, /*seed=*/1, /*roughness=*/0.5, /*octaves=*/4);
auto scaled = maplite::style::RasterOps::scalar(noisy, QStringLiteral("mul"), 100.0);
auto contourLines = maplite::style::RasterOps::contours(scaled, /*interval=*/20.0, /*base=*/0.0);
```

## 3. STAC / Sentinel Hub / 时序影像镶嵌

```cpp
#include "maplite/source/ImageryServices.h"

// STAC API 搜索 URL 与解析
QString searchUrl = maplite::source::StacClient::searchUrl(
    QStringLiteral("https://earth-search.aws.element84.com/v1"),
    maplite::Extent{116.0, 39.5, 117.0, 40.5},
    QStringLiteral("2025-01-01T00:00:00Z"),
    QStringLiteral("2025-12-31T23:59:59Z"),
    {QStringLiteral("sentinel-2-l2a")},
    /*limit=*/5);

// Sentinel Hub Process API 请求构建与鉴权头
QString shUrl = maplite::source::SentinelHubClient::processUrl();
QByteArray shBody = maplite::source::SentinelHubClient::buildProcessBody(
    maplite::Extent{116.0, 39.5, 117.0, 40.5}, 512, 512,
    QStringLiteral("//VERSION=3\nfunction setup(){return{input:['B04','B03','B02'],output:{bands:3}};}"
                   "function evaluatePixel(s){return[s.B04*2.5,s.B03*2.5,s.B02*2.5];}"),
    QStringLiteral("2025-06-01T00:00:00Z"),
    QStringLiteral("2025-06-30T23:59:59Z"));
auto shHeaders = maplite::source::SentinelHubClient::authHeaders(QByteArray("YOUR_ACCESS_TOKEN"));
Q_UNUSED(shUrl); Q_UNUSED(shBody); Q_UNUSED(shHeaders);

// 时序 URL 模板与多期镶嵌
QString url = maplite::source::TimeSeriesImagery::datedUrl(
    QStringLiteral("https://example.com/{date}/{z}/{x}/{y}.png"), {5, 26, 12}, QDate(2025, 6, 1));
QImage mosaic = maplite::source::TimeSeriesImagery::mosaic(
    datedImages, maplite::source::TimeSeriesImagery::MosaicMode::Latest);
```

## 4. 读取 Zarr v2 数据立方

```cpp
#include "maplite/source/ZarrArray.h"

auto arr = maplite::source::ZarrArray::open(QStringLiteral("/path/to/dataset.zarr"));
if (arr.isValid()) {
    double val = 0.0;
    arr.valueAt({0, 10, 20}, &val);
    QVector<int> outShape;
    QVector<double> slice = arr.slice(/*dim=*/0, /*index=*/0, &outShape);
    maplite::style::DataTile tile = arr.toDataTile(/*timeIndex=*/0, /*timeDim=*/0);
}
```

支持未压缩多 chunk 的 `|u1` / `<i2` / `<i4` / `<f4` / `<f8` 数据类型。
