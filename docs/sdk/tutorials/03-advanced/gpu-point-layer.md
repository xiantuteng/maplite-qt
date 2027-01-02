---
title: 高级功能：GPU 批量点（GpuPointLayer）
description: 深入讲解 GpuPointLayer 的渲染路径、数据结构、完整用法、颜色/尺寸调参技巧与真实效果截图
---

# 高级功能：GPU 批量点（`GpuPointLayer`）

- **阶段**：高级功能
- **核心头文件**：`maplite/layer/GpuPointLayer.h`
- **源码实现**：`src/layer/GpuPointLayer.cpp`、`src/render/GpuPointRenderer.cpp`
- **对应示例**：`examples/04_layers_offline/main.cpp`

当点数量达到**数千到数十万级**且不需要复杂的图标/文字标注时，为每个点创建独立 `Feature` 与 `QPainter` 样式会带来较大开销。`GpuPointLayer` 使用轻量 `GpuPoint` 结构体存储点位，是海量点数据的首选图层。

---

## 1. 效果截图

![GPU 批量点 GpuPointLayer 渲染效果](../images/gpu_point_layer.png)

> 图中为 1,600 个按 HSV 色谱与不同半径渲染的 `GpuPoint` 批量点矩阵。

---

## 2. 实现原理与双渲染路径

每个点仅包含 3 个字段（`include/maplite/layer/GpuPointLayer.h`）：

```cpp
struct GpuPoint {
    Coordinate coord;                              // 视图投影坐标（如 EPSG:3857）
    QColor color = QColor(255, 110, 40, 230);      // 单点颜色（无效时回退到图层 color()）
    float size = 8.0f;                             // 单点像素直径
};
```

- **实时 OpenGL 渲染路径**：`MapRenderer` 在 GLSL 3.3 Core 着色器中批量绘制点精灵，避免逐要素创建 `QPainter` 画刷与路径。
- **离屏 / 无 GL 回退路径**：`GpuPointRenderer::paintCpu()`（见 `src/render/GpuPointRenderer.cpp`）遍历 `layer.points()`，经 `VectorStyleRenderer::projectPoint()` 投影后用 `painter.drawEllipse(px, size * 0.5, size * 0.5)` 绘制圆点，保证 `renderToImage()`、PDF 导出与无头 CI 测试结果一致。

---

## 3. 完整用法示例

```cpp
#include "maplite/core/Projection.h"
#include "maplite/layer/GpuPointLayer.h"

auto gpu = std::make_shared<maplite::layer::GpuPointLayer>();
gpu->setId(QStringLiteral("gpu-points"));
gpu->setName(QStringLiteral("海量点位"));
gpu->setZIndex(10);

// 一次性批量写入（比逐个 addPoint 更高效，只触发一次 changed 信号）
QVector<maplite::GpuPoint> pts;
pts.reserve(1600);
for (int i = 0; i < 1600; ++i) {
    const int row = i / 40;
    const int col = i % 40;
    const double lon = 116.16 + col * 0.012;
    const double lat = 39.72 + row * 0.009;
    QColor c = QColor::fromHsv((row * 6 + col * 4) % 360, 210, 240, 215);
    pts.push_back({maplite::proj::fromLonLat(lon, lat), c,
                   static_cast<float>(5.0 + (i % 5) * 1.4)});
}
gpu->setPoints(pts);

// 统一颜色/统一尺寸覆盖选项
gpu->setColor(QColor(0, 188, 212, 220)); // 当某个 GpuPoint::color 无效时使用
gpu->setPointSize(6.0f);
gpu->setUsePointSize(false);             // false = 保留每点各自 size；true = 全部使用 pointSize()

mapWidget->map()->addLayer(gpu);
```

---

## 4. 参数详解与调优指南

| 方法（Getter / Setter） | 类型 | 默认值 | 说明与调优建议 |
| :--- | :--- | :--- | :--- |
| `points()` / `setPoints(pts)` | `QVector<GpuPoint>` | 空 | 整批替换并只发射一次 `changed()`；大批量导入首选 |
| `addPoint(pt)` / `addPoints(pts)` | — | — | 增量追加（尽量用 `addPoints` 批量追加减少重绘） |
| `clearPoints()` | — | — | 清空点位并释放数组 |
| `color()` / `setColor(c)` | `QColor` | `(255,110,40,230)` | 图层默认色；仅在单点 `p.color.isValid() == false` 时生效 |
| `pointSize()` / `setPointSize(sz)` | `float` | `8.0f` | 统一覆盖尺寸（像素），需配合 `setUsePointSize(true)` 生效 |
| `usePointSize()` / `setUsePointSize(bool)` | `bool` | `false` | 设为 `true` 可一键将所有点切换为统一大小（如缩小视图时压小点径） |

### 与 `VectorLayer` / `ClusterSource` 的选型建议

| 点数量 / 需求 | 推荐方案 |
| :--- | :--- |
| `< 1,000` 且需要星形/图标/复杂文字注记 | `VectorLayer` |
| `1,000..100,000` 且需要统计聚簇数字 | `ClusterSource` + `VectorLayer` |
| `> 1,000` 且只需高速圆点散点渲染 | **`GpuPointLayer`** |
| 需要表达连续空间密度渐变 | `HeatmapLayer` |

---

## 5. 常见问题与排查

- **设置了 `setPointSize(16.0f)` 但画面没变**：默认 `usePointSize()` 是 `false`（优先使用每个 `GpuPoint` 自身的 `size`）。必须同时调用 `gpu->setUsePointSize(true)` 才会统一生效。
- **循环调用 `addPoint()` 很慢**：每次 `addPoint()` 都会触发图层 `changed()`；请先填充到 `QVector<GpuPoint>` 再一次性 `setPoints(pts)` 或 `addPoints(pts)`。
