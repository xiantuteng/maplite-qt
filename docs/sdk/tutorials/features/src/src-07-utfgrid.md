---
title: SRC-07：UTFGrid 交互属性瓦片查询
description: 详解 UtfGrid::parse 与 queryAtPixel 的低开销悬停/点击属性检索原理与用法
---

# SRC-07：UTFGrid 交互属性瓦片查询

- **REQ 编号**：`SRC-07`
- **核心头文件**：`maplite/source/ServiceParsers.h`

## 1. 实现原理

UTFGrid 将 256×256 瓦片压缩为字符编码网格（通常 64×64），通过像素坐标反查 `key` 再从 `data` JSON 字典取出要素属性，无需在前端解析完整矢量几何即可实现毫秒级悬停提示。

## 2. 完整用法示例

```cpp
#include "maplite/source/ServiceParsers.h"

auto grid = maplite::source::UtfGrid::parse(utfGridJsonBytes, /*tileSize=*/256);
if (grid.isValid()) {
    QVariantMap props = grid.queryAtPixel(/*px=*/128, /*py=*/96);
    if (!props.isEmpty()) {
        qDebug() << "命中属性:" << props;
    }
}
```
