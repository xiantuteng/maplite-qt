---
title: 高级功能 02：样式表达式、Mapbox 样式与富文本注记
description: 学习使用声明式 JSON 样式表达式 StyleExpression、Mapbox/MapLibre GL v8 样式与 RichText 富文本注记
---

# 高级功能 02：样式表达式、Mapbox 样式与富文本注记

- **阶段**：高级功能
- **核心头文件**：`maplite/style/StyleExpression.h`、`maplite/style/MapboxStyle.h`、`maplite/style/RichText.h`

---

## 1. 声明式样式表达式（`StyleExpression`）

支持 JSON 数组表达式实现数据驱动过滤与动态样式：

```cpp
#include "maplite/style/StyleExpression.h"
#include <QJsonDocument>

// 1. 过滤表达式：仅显示 pop >= 500000 的要素
const QJsonValue filterExpr = QJsonDocument::fromJson(
    R"([">=", ["get", "pop"], 500000])").array();
vectorLayer->setFilter(maplite::style::StyleExpression::makeFilter(filterExpr));

// 2. 校验表达式合法性
QString err;
if (!maplite::style::StyleExpression::isValid(filterExpr, &err)) {
    qWarning() << "表达式无效:" << err;
}

// 3. 基于 JSON 构建动态样式函数
const QJsonObject styleJson = QJsonDocument::fromJson(R"({
    "stroke": {
        "color": ["case", [">", ["get", "level"], 2], "#e53935", "#1976d2"],
        "width": ["interpolate", ["linear"], ["zoom"], 4, 1.5, 12, 4.0]
    }
})").object();
vectorLayer->setStyleFunction(maplite::style::StyleExpression::makeStyleFunction(styleJson));
```

## 2. 矢量瓦片 Mapbox / MapLibre GL v8 样式

```cpp
#include "maplite/style/MapboxStyle.h"

QString error;
auto mbStyle = maplite::style::MapboxStyle::fromFile(QStringLiteral("style.json"), &error);
if (mbStyle && mbStyle->isValid()) {
    // 方式 A：应用到 XYZTileSource（矢量底图）
    mapWidget->baseMapSource()->setStyle(mbStyle);

    // 方式 B：应用到 VectorTileLayer
    vectorTileLayer->setMapboxStyle(mbStyle);
}
```

## 3. 富文本注记（`RichText`）

支持轻量 HTML 子集：`<b>`、`<strong>`、`<i>`、`<em>`、`<u>`、`<span style="color;font-size">`、`<br/>`。

```cpp
#include "maplite/style/RichText.h"

maplite::style::TextStyle base;
base.fontSize = 14.0f;
base.color = Qt::black;

const auto spans = maplite::style::RichText::parse(
    QStringLiteral("<b>站点告警</b> <span style=\"color:#d32f2f;font-size:18px\">3级</span><br/><i>请及时核查</i>"),
    base);

// 渲染为 QImage，可直接挂载为 Overlay 弹窗
QImage richImg = maplite::style::RichText::renderToImage(spans, base, /*width=*/240);
auto* label = new QLabel;
label->setPixmap(QPixmap::fromImage(richImg));
mapWidget->showOverlayPopup(QStringLiteral("rich-note"), label,
                            maplite::proj::fromLonLat(116.40, 39.91));
```

## 4. 验收要点

- 修改要素属性 `pop`/`level` 后，过滤与样式表达式实时生效；
- 富文本标签正确解析加粗、颜色、字号缩放与换行。
