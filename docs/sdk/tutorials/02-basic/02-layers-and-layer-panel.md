---
title: 基础功能 02：图层栈、图层面板与裁剪卷帘
description: 掌握 BaseLayer 通用属性、LayerGroup 分组、LayerListModel 绑定与几何/范围/视口裁剪、卷帘及放大镜
---

# 基础功能 02：图层栈、图层面板与裁剪卷帘

- **阶段**：基础功能
- **核心头文件**：`maplite/layer/BaseLayer.h`、`maplite/qt/LayerListModel.h`、`maplite/qt/MapWidget.h`
- **对应示例**：`examples/04_layers_offline/main.cpp`

---

## 1. 图层属性与分组管理（`LayerGroup`）

所有图层继承 `BaseLayer`，统一支持 `id()`/`setId()`、`name()`/`setName()`、`visible()`/`setVisible()`、`opacity()`/`setOpacity()`、`zIndex()`/`setZIndex()`、`minZoom()`/`maxZoom()`。

> **前置条件**：以下示例中 `layerA` / `layerB` 为已创建的 `std::shared_ptr<maplite::layer::BaseLayer>` 子类实例；`panel`、`upBtn`、`downBtn` 为常规 Qt Widgets 容器与按钮。

```cpp
auto group = std::make_shared<maplite::layer::LayerGroup>();
group->setId(QStringLiteral("biz-group"));
group->setName(QStringLiteral("业务图层组"));
group->setOpacity(0.85);
group->addLayer(layerA);
group->addLayer(layerB);
mapWidget->map()->addLayer(group);

// 递归计算子图层实际显隐与透明度（会乘以父组透明度）
bool vis = group->effectiveVisible(layerA.get());
double opa = group->effectiveOpacity(layerA.get());

// 按 id 递归查找图层
auto found = mapWidget->map()->layerById(layerA->id());
```

## 2. 绑定右侧图层管理面板（`LayerListModel`）

```cpp
#include "maplite/qt/LayerListModel.h"

auto* listView = new QListView(panel);
auto* model = new maplite::qt::LayerListModel(listView);
model->setMap(mapWidget->map());
listView->setModel(model);

// 上移 / 下移当前选中图层
QObject::connect(upBtn, &QPushButton::clicked, [listView, model]() {
    model->moveLayerUp(listView->currentIndex().row());
});
QObject::connect(downBtn, &QPushButton::clicked, [listView, model]() {
    model->moveLayerDown(listView->currentIndex().row());
});
```

`LayerListModel` 原生支持复选框切换显隐、双击编辑重命名以及自定义角色：`LayerIdRole`、`LayerTypeRole`、`OpacityRole`、`ZIndexRole`、`NameRole`。

## 3. 图层裁剪、卷帘与局部放大镜

![热力图图层卷帘对比效果](../images/layer_swipe.png)

```cpp
// 1. 垂直卷帘：仅在视口左侧 50% 显示指定图层
mapWidget->setLayerSwipe(QStringLiteral("heatmap-layer"), 0.5, Qt::Vertical);

// 2. 视口归一化矩形裁剪（0..1）
mapWidget->setLayerViewportClip(QStringLiteral("my-layer"), QRectF(0.15, 0.15, 0.7, 0.7));

// 3. 地理范围限制
mapWidget->setLayerExtentLimit(QStringLiteral("my-layer"), ext3857);

// 4. 多边形几何裁剪（仅在该多边形内渲染与命中）
mapWidget->setLayerClipGeometry(QStringLiteral("my-layer"), clipPolygon);

// 清除指定图层的全部裁剪
mapWidget->clearLayerClipping(QStringLiteral("heatmap-layer"));

// 5. 局部放大镜（默认半径 90px，倍率 2.5）
mapWidget->setMagnifierOptions(100.0, 2.5);
mapWidget->setMagnifierCenter(QPointF(500, 350));
mapWidget->setMagnifierEnabled(true);
```

## 4. 验收要点

- 图层面板实时显示图层列表，勾选/重命名/上移/下移后地图立即同步刷新；
- 拖动卷帘滑块时目标图层沿分隔线平滑裁剪。
