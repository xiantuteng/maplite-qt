---
title: LAYER-06：矢量瓦片图层（VectorTileLayer）
description: 详解 VectorTileLayer / VectorTileSource / MvtFormat 的解析、按源图层样式路由、Mapbox 样式与要素查询
---

# LAYER-06：矢量瓦片图层（`VectorTileLayer`）

- **REQ 编号**：`LAYER-06`
- **核心头文件**：`maplite/layer/BaseLayer.h`、`maplite/source/VectorTileSource.h`、`maplite/format/MvtFormat.h`

## 1. 功能定位与实现原理

矢量瓦片（MVT v2.1）将矢量几何压缩为轻量 Protobuf 切片，客户端按需解析并在当前像素比下高清晰渲染。MapLiteQt 内置零外部 Protobuf 代码生成的 Wire 解码器，支持自动检测 gzip 魔数并经 `zlib` 解压。

## 2. 完整用法示例

```cpp
auto* vtSrc = new maplite::source::VectorTileSource(mapWidget);
auto vtLayer = std::make_shared<maplite::layer::VectorTileLayer>();
vtLayer->setId(QStringLiteral("vt-layer"));
vtLayer->setSource(vtSrc);

// 方式 A：绑定 Mapbox / MapLibre GL v8 样式
QString err;
vtLayer->setMapboxStyleJson(styleJsonBytes, &err);

// 方式 B：按要素属性自定义样式函数与过滤
vtLayer->setFilter([](const maplite::Feature& f, double) {
    return f.property(QStringLiteral("class")).toString() != QStringLiteral("minor");
});
mapWidget->map()->addLayer(vtLayer);
```

## 3. 参数调优建议

- 通过 `MapboxStyle` 控制 `minzoom`/`maxzoom` 可显著减少低缩放级别下的绘制开销；
- 磁盘缓存保存原始 PBF，切换 HiDPI 显示倍率时会自动按新倍率重新光栅化。
