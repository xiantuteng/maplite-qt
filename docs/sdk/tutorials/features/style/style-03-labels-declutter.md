---
title: STYLE-03：注记样式与标签避让
description: 详解 TextStyle 描边光晕、背景框、沿折线排布及 LabelDeclutter 碰撞避让机制
---

# STYLE-03：注记样式与标签避让

- **REQ 编号**：`STYLE-03`
- **核心头文件**：`maplite/feature/Style.h`、`maplite/style/LabelDeclutter.h`

## 1. 完整用法示例

```cpp
maplite::style::TextStyle txt;
txt.text = QStringLiteral("重点监测站");
txt.fontSize = 13.0f;
txt.bold = true;
txt.offsetY = -24.0;
txt.fill = maplite::style::Fill{QColor(20, 30, 45)};
txt.stroke = maplite::style::Stroke{Qt::white, 3.0f}; // 白色光晕
txt.placement = maplite::style::TextPlacement::Point; // 或 LineString 沿线排布
```
