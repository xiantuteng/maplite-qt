---
title: RAS-02：数据瓦片与像元数值查询（DataTile）
description: 详解 maplite::style::DataTile 的多波段内存布局、at/setAt、sample 地理像元查询与 toImage 可视化
---

# RAS-02：数据瓦片与像元数值查询（`DataTile`）

- **REQ 编号**：`RAS-02`
- **核心头文件**：`maplite/style/RasterStyle.h`

## 1. 实现原理

`DataTile` 采用 band-major 扁平数组存储：`values[band * width * height + y * width + x]`，支持多波段浮点科学数据与 NoData 标记。

## 2. 完整用法示例

```cpp
maplite::style::DataTile tile;
tile.width = 64; tile.height = 64; tile.bands = 1;
tile.values.fill(100.0f, 64 * 64);
tile.extent = maplite::Extent{116.0, 39.5, 117.0, 40.5};
tile.projection = QStringLiteral("EPSG:4326");

float val = 0.0f;
if (tile.sample(maplite::Coordinate{116.4, 39.9}, /*band=*/0, &val)) {
    qDebug() << "像元值:" << val;
}
QImage preview = tile.toImage();
```
