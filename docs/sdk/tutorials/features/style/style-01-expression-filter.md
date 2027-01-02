---
title: STYLE-01：声明式样式表达式与要素过滤
description: 详解 StyleExpression 支持的运算符、makeFilter 过滤与 makeStyleFunction 嵌套 JSON 动态样式
---

# STYLE-01：声明式样式表达式与要素过滤

- **REQ 编号**：`STYLE-01`
- **核心头文件**：`maplite/style/StyleExpression.h`
- **源码实现**：`src/style/StyleExpression.cpp`

## 1. 完整用法示例

```cpp
// 过滤表达式
const QJsonValue filterExpr = QJsonDocument::fromJson(R"([">=", ["get", "pop"], 500000])").array();
vectorLayer->setFilter(maplite::style::StyleExpression::makeFilter(filterExpr));

// 嵌套 JSON 动态样式函数（注意是 "stroke": { "color", "width" }）
const QJsonObject styleJson = QJsonDocument::fromJson(R"({
    "stroke": {
        "color": ["case", [">", ["get", "level"], 2], "#e53935", "#1976d2"],
        "width": ["interpolate", ["linear"], ["zoom"], 4, 1.5, 12, 4.0]
    }
})").object();
vectorLayer->setStyleFunction(maplite::style::StyleExpression::makeStyleFunction(styleJson));
```
