---
title: STYLE-EDIT：运行时修改单个要素样式
description: 详解 VectorSource::setFeatureStyle、setFeatureStyles 与 clearFeatureStyle 动态高亮与恢复
---

# STYLE-EDIT：运行时修改单个要素样式

- **核心头文件**：`maplite/source/VectorSource.h`

## 1. 高亮与恢复（独立调用）

```cpp
// 高亮（自动发出 featureChanged / changed 并重绘）
vectorSource->setFeatureStyle(QStringLiteral("pt-circle"), highlightStyle);

// 恢复图层默认样式
vectorSource->clearFeatureStyle(QStringLiteral("pt-circle"));
```
