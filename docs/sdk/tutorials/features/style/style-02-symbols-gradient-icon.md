---
title: STYLE-02：点线面符号、渐变填充与图标滤镜
description: 详解 CircleStyle、RegularShapeStyle、IconStyle（裁切/灰度/反色/亮度/对比度）、虚线 Stroke 与渐变 Fill
---

# STYLE-02：点线面符号、渐变填充与图标滤镜

- **REQ 编号**：`STYLE-02`
- **核心头文件**：`maplite/feature/Style.h`
- **效果截图**：

![矢量符号样式渲染效果](../../images/vector_styles.png)

## 1. 完整用法示例

```cpp
// 线性渐变填充 + 虚线描边
maplite::style::Fill gf;
gf.gradientType = maplite::style::Fill::GradientType::Linear;
gf.gradientStops = {{0.0, QColor(76, 175, 80, 140)}, {1.0, QColor(0, 150, 136, 200)}};
maplite::style::Stroke dashed{QColor(233, 30, 99, 235), 4.5f, {14.0f, 7.0f}};

// 图标裁切与滤镜
maplite::style::IconStyle icon;
icon.src = QStringLiteral("assets/vector/marker_pin.png");
icon.anchor = QPointF(0.5, 1.0);
icon.crop = QRectF(0.0, 0.0, 1.0, 1.0); // 归一化精灵表裁切
icon.grayscale = false;
icon.invert = false;
icon.brightness = 0.0f; // -1..1
icon.contrast = 0.0f;   // -1..1
```
