---
title: STYLE-DRAW：交互式绘制与橡皮筋实时预览
description: 详解 DrawInteraction 的 Point/LineString/Polygon/Circle 绘制、sketchStyle 与 featureStyle 配置
---

# STYLE-DRAW：交互式绘制与橡皮筋实时预览

- **核心头文件**：`maplite/interaction/Interaction.h`

```cpp
auto draw = std::make_shared<maplite::DrawInteraction>(source, maplite::DrawType::Polygon);
draw->setFeatureStyle(myPolyStyle);
mapWidget->map()->addInteraction(draw);
draw->setActive(true);
// 单击加点、移动预览橡皮筋、双击或回车完成、Esc 取消
```
