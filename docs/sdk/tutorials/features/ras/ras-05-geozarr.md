---
title: RAS-05：GeoZarr / Zarr v2 数据立方读取
description: 详解 ZarrArray::open、valueAt、slice 多维切片与 toDataTile 转栅格数据瓦片
---

# RAS-05：GeoZarr / Zarr v2 数据立方读取

- **REQ 编号**：`RAS-05`
- **核心头文件**：`maplite/source/ZarrArray.h`

## 1. 支持规格

读取本地 `.zarray` / `.zattrs` 目录结构，支持未压缩多 chunk、dtype `|u1` / `<i2` / `<i4` / `<f4` / `<f8` 及稀疏缺失 chunk 自动填充。

## 2. 完整用法示例

```cpp
auto arr = maplite::source::ZarrArray::open(QStringLiteral("/path/to/dataset.zarr"));
if (arr.isValid()) {
    double v = 0.0;
    arr.valueAt({0, 10, 20}, &v);
    QVector<int> outShape;
    QVector<double> timeSlice = arr.slice(/*dim=*/0, /*index=*/0, &outShape);
    maplite::style::DataTile tile = arr.toDataTile(/*timeIndex=*/0, /*timeDim=*/0);
}
```
