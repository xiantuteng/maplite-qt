---
title: RAS-03：栅格样式（色带/拉伸/波段/亮度对比度）
description: 详解 RasterStyle 的 StretchMode、BandSource、色带映射、NoData 透明与 JSON 序列化
---

# RAS-03：栅格样式（色带/拉伸/波段/亮度对比度）

- **REQ 编号**：`RAS-03`
- **核心头文件**：`maplite/style/RasterStyle.h`

## 1. 完整用法示例

```cpp
maplite::style::RasterStyle style;
style.setStretchMode(maplite::style::RasterStyle::StretchMode::PercentClip);
style.setPercentClip(2.0);
style.setBandSource(maplite::style::RasterStyle::BandSource::Luminance);
style.setColorRamp({
    {0.0,   QColor(30, 60, 140)},
    {128.0, QColor(80, 180, 90)},
    {255.0, QColor(240, 240, 230)},
});
style.setBrightness(0.05);
style.setContrast(0.15);
style.setGamma(1.1);
style.setNodata(-9999.0, true);

QImage out = style.apply(srcImage);
QJsonObject saved = style.toJson();
```
