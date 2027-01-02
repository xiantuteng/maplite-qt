---
title: RAS-04：STAC、Sentinel Hub 与时序影像镶嵌
description: 详解 StacClient、SentinelHubClient 与 TimeSeriesImagery 的搜索、处理请求构建与多期影像镶嵌
---

# RAS-04：STAC、Sentinel Hub 与时序影像镶嵌

- **REQ 编号**：`RAS-04`
- **核心头文件**：`maplite/source/ImageryServices.h`

## 1. 完整用法示例

```cpp
#include "maplite/source/ImageryServices.h"

// STAC 搜索 URL
QString searchUrl = maplite::source::StacClient::searchUrl(
    QStringLiteral("https://earth-search.aws.element84.com/v1"),
    maplite::Extent{116.0, 39.5, 117.0, 40.5},
    QStringLiteral("2025-01-01T00:00:00Z"), QStringLiteral("2025-12-31T23:59:59Z"),
    {QStringLiteral("sentinel-2-l2a")}, 5);

// Sentinel Hub Process API 请求体与鉴权头
QString shUrl = maplite::source::SentinelHubClient::processUrl();
QByteArray body = maplite::source::SentinelHubClient::buildProcessBody(
    maplite::Extent{116.0, 39.5, 117.0, 40.5}, 512, 512,
    QStringLiteral("//VERSION=3\nfunction setup(){return{input:['B04','B03','B02'],output:{bands:3}};}"
                   "function evaluatePixel(s){return[s.B04*2.5,s.B03*2.5,s.B02*2.5];}"),
    QStringLiteral("2025-06-01T00:00:00Z"), QStringLiteral("2025-06-30T23:59:59Z"));
auto headers = maplite::source::SentinelHubClient::authHeaders(QByteArray("YOUR_TOKEN"));

// 时序 URL 与多期镶嵌
QString dated = maplite::source::TimeSeriesImagery::datedUrl(
    QStringLiteral("https://example.com/{date}/{z}/{x}/{y}.png"), {5, 26, 12}, QDate(2025, 6, 1));
```
