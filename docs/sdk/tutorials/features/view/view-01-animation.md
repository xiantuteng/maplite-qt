---
title: VIEW-01：视图动画与平滑飞行
description: 详解 View::animateTo / animateSequence 与 MapWidget::flyToAnimated 的插值原理、缓动函数、取消机制与参数调优
---

# VIEW-01：视图动画与平滑飞行

- **REQ 编号**：`VIEW-01`
- **核心头文件**：`maplite/core/View.h`、`maplite/qt/MapWidget.h`
- **源码实现**：`src/core/View.cpp`、`src/qt/MapWidget.cpp`

## 1. 功能定位与适用场景

在城市切换、告警定位、巡航漫游和 2D/3D 视角过渡时，生硬跳转会破坏用户的空间方位感。`View::animateTo()` / `animateSequence()` 和 `MapWidget::flyToAnimated()` 提供可中断、可自定义缓动曲线的平滑视图过渡能力。

## 2. 实现原理

- **`MapWidget::flyToAnimated()`**：内部使用 `QElapsedTimer` 记录起始时间，通过 `animTimer_` 逐帧插值中心点、缩放级别与俯仰角，并在长距离飞行时叠加轻微的缩放“拉远-拉近”抛物线（`flyZoomDip_`），增强空间感；结束时触发 `flyFinished()`。
- **`View::animateTo()` / `animateSequence()`**：支持多段目标状态串联执行。每段按 `easing(t)` 映射进度（默认 smoothstep：$3t^2 - 2t^3$），并暴露 `stepAnimation(qint64 nowMs)` 供确定性单元测试。再次调用会自动取消当前动画并发出 `animationCanceled()`。

## 3. 完整用法示例

```cpp
// 方式一：MapWidget 快捷飞行动画
mapWidget->flyToAnimated(121.4737, 31.2304, /*zoom=*/12.0, /*pitchDeg=*/45.0, /*durationMs=*/1500);
QObject::connect(mapWidget, &maplite::qt::MapWidget::flyFinished, []() {
    qDebug() << "飞行完成";
});

// 方式二：View 多段路径漫游动画
maplite::View* view = mapWidget->map()->view();
maplite::View::AnimationOptions seg1;
seg1.center = maplite::proj::fromLonLat(116.3974, 39.9093);
seg1.zoom = 12.0;
seg1.durationMs = 800;

maplite::View::AnimationOptions seg2;
seg2.center = maplite::proj::fromLonLat(121.4737, 31.2304);
seg2.zoom = 11.0;
seg2.rotationRad = 0.2;
seg2.durationMs = 1200;
seg2.easing = [](double t) { return t * t * (3.0 - 2.0 * t); };

view->animateSequence({seg1, seg2});
```

## 4. 参数详解与调优指南

| 方法 / 字段 | 默认值 | 调大效果 | 调小效果 |
| :--- | :--- | :--- | :--- |
| `flyToAnimated(lon, lat, zoom, pitchDeg, durationMs)` | `pitchDeg=45.0`, `durationMs=1500` | 过渡更从容舒缓 | 响应更迅速干脆 |
| `AnimationOptions::durationMs` | `300` ms | 单段动画更慢 | 单段动画更快 |
| `AnimationOptions::easing` | smoothstep | 可传入线性/缓入/缓出/弹性曲线 | — |
| `stopAnimations()` / `cancelAnimation()` | — | 立即中断当前飞行与惯性滑动 | — |

## 5. 常见问题与排查

- **2D 模式下传入 `pitchDeg = 45` 没倾斜**：2D 模式强制将 `pitch` 约束为 `0°`；如需倾斜视角请先切换 `setViewMode(ViewMode::Mode3D)`。
- **拖拽地图时动画还在拉回**：在交互开始或用户取消按钮中调用 `stopAnimations()`。
