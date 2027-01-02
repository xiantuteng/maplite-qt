---
title: 高级功能：要素路径与逐帧动画（FeatureAnimator）
description: 深入讲解 FeatureAnimator 的定时器驱动、路径插值、缓动、逐帧索引与自定义回调原理，含完整用法、调参指南与真实效果截图
---

# 高级功能：要素路径与逐帧动画（`FeatureAnimator`）

- **阶段**：高级功能
- **核心头文件**：`maplite/interaction/FeatureAnimation.h`
- **源码实现**：`src/interaction/FeatureAnimation.cpp`

`FeatureAnimator` 是轻量级 `QObject` 动画控制器，用于驱动 `VectorSource` 中指定要素沿折线路径平滑移动，或通过逐帧索引与 `updateCallback` 实现**标记脉冲、轨迹回放、车辆/无人机巡检**等动画效果。

---

## 1. 效果截图

![要素路径动画 FeatureAnimator 渲染效果](../images/feature_animator.png)

> 红色圆点沿蓝色虚线航线平滑插值运动，图中展示在 `55%` 进度（`stepAnimation(2200)` / `durationMs = 4000`）时的实时位置。

---

## 2. 实现原理（对照 `src/interaction/FeatureAnimation.cpp`）

1. **驱动时钟**：
   - 内部持有 `QTimer`（固定间隔 `16 ms`，约 60 FPS）和 `QElapsedTimer clock_`。
   - 调用 `start()` 后启动定时器并立即 `applyProgress(0.0)`；每帧调用 `stepAnimation(clock_.elapsed())`。
2. **进度与缓动**：
   - 线性进度按 `elapsedMs / durationMs` 计算（`loop == true` 时取模循环）。
   - 若设置了 `easing` 函数（输入 `[0, 1]` 输出 `[0, 1]`），则先经缓动映射再插值。
3. **路径插值与逐帧索引**：
   - 沿 `path` 折线序列按进度插值更新目标要素几何坐标，并通知 `VectorSource::notifyFeatureChanged(featureId)` 触发地图刷新。
   - `currentFrame()` 计算公式：`clamp(floor(progress * frameCount), 0, frameCount - 1)`，同时写入要素属性 `properties[frameProperty]`（默认 `"frame"`），供样式函数切换雪碧图/多帧图标。
4. **可测试的确定性推进**：
   - 暴露 `stepAnimation(qint64 elapsedMs)`，在单元测试或导出动画帧序列时可直接传入精确毫秒数，不依赖真实系统时钟。

---

## 3. 完整用法示例

```cpp
#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/FeatureAnimation.h"
#include "maplite/source/VectorSource.h"

using maplite::proj::fromLonLat;

// 1. 准备路径与目标点要素
const QVector<maplite::Coordinate> path = {
    fromLonLat(116.22, 39.84),
    fromLonLat(116.33, 39.96),
    fromLonLat(116.47, 39.93),
    fromLonLat(116.58, 39.86),
};
auto drone = std::make_shared<maplite::Feature>(
    QStringLiteral("drone-1"),
    std::make_shared<maplite::geom::Point>(path.first()));
vectorSource->addFeature(drone);

// 2. 创建并配置 FeatureAnimator
auto* anim = new maplite::FeatureAnimator(vectorSource, QStringLiteral("drone-1"), mapWidget);
anim->setPath(path);
anim->setDurationMs(4000);
anim->setLoop(true);
anim->setEasing([](double t) { return t * t * (3.0 - 2.0 * t); }); // smoothstep 缓入缓出
anim->setFrameCount(4);
anim->setFrameProperty(QStringLiteral("frame"));

// 可选：每帧动态更新属性（例如脉冲缩放）
anim->setUpdateCallback([](maplite::Feature& f, double progress, int frame) {
    f.properties().insert(QStringLiteral("pulse"), 0.5 + 0.5 * std::sin(progress * 6.28318));
    f.properties().insert(QStringLiteral("frame"), frame);
});

// 3. 监听生命周期信号
QObject::connect(anim, &maplite::FeatureAnimator::updated, [](double progress) {
    qDebug() << "动画进度:" << progress;
});
QObject::connect(anim, &maplite::FeatureAnimator::finished, []() {
    qDebug() << "动画播放结束";
});

// 4. 启动播放
anim->start();
```

控制状态切换：`anim->pause()`、`anim->resume()`、`anim->stop()`、`anim->reset()`。

---

## 4. 参数详解与调优指南

| 方法（Getter / Setter） | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `source()` / `setSource(src)` | `VectorSource*` | 构造传入 | 目标矢量源（内部使用 `QPointer`，源销毁后安全置空） |
| `featureId()` / `setFeatureId(id)` | `QString` | 构造传入 | 要驱动的要素 ID |
| `path()` / `setPath(coords)` | `QVector<Coordinate>` | 空 | 投影坐标路径点列（为空时仅执行 `updateCallback` 与逐帧索引） |
| `durationMs()` / `setDurationMs(ms)` | `int` | `1000` | 单轮动画总时长（最小钳制为 `1 ms`） |
| `loop()` / `setLoop(bool)` | `bool` | `false` | `true` 时无限循环；`false` 时到达 `1.0` 自动停止并发出 `finished()` |
| `setEasing(fn)` | 回调 | 线性 | 缓动函数，输入/输出 `[0, 1]` |
| `frameCount()` / `setFrameCount(n)` | `int` | `1` | 逐帧动画总帧数（≥1） |
| `frameProperty()` / `setFrameProperty(name)` | `QString` | `"frame"` | 写入当前帧索引的要素属性名 |
| `setUpdateCallback(fn)` | 回调 | 空 | 每帧回调 `(Feature&, double progress, int frame)` |

---

## 5. 常见问题与排查

- **动画启动后要素不动**：检查 `featureId` 是否已存在于 `vectorSource` 中，以及 `path` 是否与视图投影一致（`EPSG:3857` 需用 `fromLonLat()` 转换）。
- **只想要呼吸脉冲不移动位置**：不要调用 `setPath()`（保持路径为空），仅在 `setUpdateCallback()` 中更新自定义属性，由 `VectorLayer::setStyleFunction()` 读取该属性调整半径或透明度。
- **如何做确定性截图或单元测试**：`anim->start(); anim->pause(); anim->stepAnimation(2200);` 可将要素精确停在指定毫秒位置。
