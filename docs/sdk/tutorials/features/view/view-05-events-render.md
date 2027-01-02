---
title: VIEW-05：视图生命周期事件与显式渲染调度
description: 详解 moveStarted / moveEnded / viewChanged / renderComplete 与 requestRender 合并帧调度原理
---

# VIEW-05：视图生命周期事件与显式渲染调度

- **REQ 编号**：`VIEW-05`
- **核心头文件**：`maplite/core/View.h`、`maplite/qt/MapWidget.h`
- **源码实现**：`src/core/View.cpp`、`src/qt/MapWidget.cpp`

## 1. 功能定位与适用场景

在地图平移/缩放过程中发起昂贵的服务端空间查询会造成卡顿。通过监听 `moveStarted()` / `moveEnded()` 可以仅在用户停手后请求数据；通过 `requestRender()` 可以合并多处修改为单次垂直同步帧重绘。

## 2. 实现原理

- `View` 在连续变更期间置位 `moving_ = true` 并发出 `moveStarted()`；停止变更一段时间后自动发出 `moveEnded()`。
- `MapWidget::requestRender()` 合并脏标记并按当前显示器刷新率调度 `frameTimer_`，避免事件洪峰触发突发重复绘制。

## 3. 完整用法示例

```cpp
auto* view = mapWidget->map()->view();
QObject::connect(view, &maplite::View::moveStarted, []() { qDebug() << "开始移动"; });
QObject::connect(view, &maplite::View::moveEnded, [view]() {
    qDebug() << "移动结束，当前缩放:" << view->zoom();
});
QObject::connect(mapWidget, &maplite::qt::MapWidget::renderComplete, []() {
    // 单帧渲染提交完成
});

// 外部修改数据后请求按刷新率合并重绘
mapWidget->requestRender();
```

## 4. 参数详解与调优指南

- `view->isMoving()`：判断当前是否处于连续移动中；
- `mapWidget->isMotionActive()`：判断是否处于拖拽/惯性/飞行或停手稳定窗口（`150 ms`）内。
