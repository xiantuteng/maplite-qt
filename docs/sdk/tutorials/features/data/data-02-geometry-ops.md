---
title: DATA-02：几何运算（缓冲/平滑/面积/长度/经纬网）
description: 详解 GeometryOps 与 Geometry 提供的距离、面积、缓冲区、平滑与空间关系判断接口
---

# DATA-02：几何运算（缓冲/平滑/面积/长度/经纬网）

- **REQ 编号**：`DATA-02`
- **核心头文件**：`maplite/geom/Geometry.h`、`maplite/geom/GeometryOps.h`

## 1. 常用几何方法

- `extent()`：获取外接包围盒
- `clone()`：深拷贝几何对象
- `transform(fromCode, toCode)`：原地投影转换
- `intersectsExtent(ext)`：包围盒/几何相交测试
- `closestPoint(c)`：求到查询点的最近点
- `Polygon::contains(c)`：考虑内洞的点在面内判定
- `Polygon::triangulate()`：外环耳切三角化

具体扩展运算（缓冲、平滑、经纬网格等）详见 `include/maplite/geom/GeometryOps.h`。
