---
title: LAYER-GROUP：图层组管理（LayerGroup）
description: 详解 LayerGroup 的树状嵌套、环检测、递归显隐与透明度传播机制
---

# LAYER-GROUP：图层组管理（`LayerGroup`）

- **核心头文件**：`maplite/layer/BaseLayer.h`
- **源码实现**：`src/layer/BaseLayer.cpp`

## 1. 实现原理

`LayerGroup` 继承自 `BaseLayer`，支持多层嵌套。`addLayer()` 内置空指针与祖先环检测（防止死循环）。`effectiveVisible()` 与 `effectiveOpacity()` 会沿组树递归计算，最终透明度为路径上所有父组与子图层透明度的乘积。

## 2. 完整用法示例

```cpp
auto group = std::make_shared<maplite::layer::LayerGroup>();
group->setId(QStringLiteral("biz-group"));
group->setName(QStringLiteral("业务图层组"));
group->setOpacity(0.8);
group->addLayer(layerA);
group->addLayer(layerB);
mapWidget->map()->addLayer(group);

// 递归查询子图层有效状态与按 ID 查找
bool vis = group->effectiveVisible(layerA.get());
double opa = group->effectiveOpacity(layerA.get());
auto found = mapWidget->map()->layerById(layerA->id());
```

## 3. 调优建议

- 将同一业务主题（如“管网”、“监控”、“气象”）归入一个 `LayerGroup`，即可一键控制整组显隐与整体透明度。
