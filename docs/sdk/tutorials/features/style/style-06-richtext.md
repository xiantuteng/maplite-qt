---
title: STYLE-06：富文本注记（RichText）
description: 详解 RichText::parse 解析 HTML 子集（b/i/u/span/br）与 renderToImage 生成浮层图片
---

# STYLE-06：富文本注记（`RichText`）

- **REQ 编号**：`STYLE-06`
- **核心头文件**：`maplite/style/RichText.h`

## 1. 完整用法示例

```cpp
maplite::style::TextStyle base;
base.fontSize = 14.0f;
base.color = Qt::black;
const auto spans = maplite::style::RichText::parse(
    QStringLiteral("<b>告警</b> <span style=\"color:#d32f2f;font-size:18px\">3级</span><br/><i>请核查</i>"),
    base);
QImage img = maplite::style::RichText::renderToImage(spans, base, 240);
```
