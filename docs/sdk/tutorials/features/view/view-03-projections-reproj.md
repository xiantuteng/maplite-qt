---
title: VIEW-03：多投影切换与底图动态重投影
description: 详解 ProjectionRegistry、内置世界投影（3857/4326/3395/UTM/Equal Earth/Mollweide）、Proj4 注册与 TileReprojector 原理
---

# VIEW-03：多投影切换与底图动态重投影

- **REQ 编号**：`VIEW-03`
- **核心头文件**：`maplite/core/Projection.h`、`maplite/reproj/TileReprojector.h`
- **源码实现**：`src/core/Projection.cpp`、`src/reproj/TileReprojector.cpp`

## 1. 功能定位与适用场景

全球专题图常需要等积投影（Equal Earth / Mollweide），国内区域工程常需 `EPSG:4326` 或 UTM 分带（`EPSG:32650`）。MapLiteQt 支持运行时无缝切换投影并自动重投影已加载底图。

## 2. 实现原理

- `ProjectionRegistry` 内置零依赖正反算公式（`3857`、`4326`、`3395`、`32601..32660`、`32701..32760`、`EPSG:8857`、`ESRI:54009`），启用 `MLQT_HAVE_PROJ=1` 时自动扩展更多 EPSG。
- `TileReprojector` 在目标瓦片空间构建控制网格并精确反投影到源投影，使用双线性重采样写入 `ReprojectedTileCache`，误差过大时自适应细分。

## 3. 完整用法示例

```cpp
// 运行时切换投影
mapWidget->setProjectionCode(QStringLiteral("EPSG:4326"));
mapWidget->setProjectionCode(QStringLiteral("EPSG:8857"));  // Equal Earth
mapWidget->setProjectionCode(QStringLiteral("ESRI:54009")); // Mollweide
mapWidget->setProjectionCode(QStringLiteral("EPSG:32650")); // UTM 50N

// 坐标与范围转换
auto merc = maplite::proj::fromLonLat(116.3974, 39.9093);
auto ll   = maplite::proj::toLonLat(merc);
auto utm  = maplite::proj::transform(ll, "EPSG:4326", "EPSG:32650");

// 注册自定义 Proj4 投影
QString err;
maplite::proj::registerProjectionFromProj4(
    QStringLiteral("CUSTOM:EQE"), QStringLiteral("+proj=eqearth +R=6371008.7714"), &err);
```

## 4. 参数详解与调优指南

| 方法 / 类型 | 说明 |
| :--- | :--- |
| `setProjectionCode(code)` | 切换视图投影并触发底图重投影 |
| `transform(coord, from, to)` | 任意已注册投影间单点转换 |
| `transformExtent(ext, from, to, samplesPerEdge = 16)` | 沿每条边采样转换范围，增大 `samplesPerEdge` 提高高纬变形区精度 |
| `ReprojectedTileCache::setCapacity(n)` | 默认 `128` 张瓦片；切换频繁或高分屏可适当增大 |

## 5. 常见问题与排查

- **切换投影后底图暂时模糊**：客户端正在异步补齐源瓦片并重采样，完成后自动清晰。
- **自定义 Proj4 注册失败**：当前内置解析子集支持 `+proj=eqearth|moll|merc|longlat` 与 `+R`。
