---
title: INT-06：自定义命中测试与自定义交互
description: 详解 VectorLayer::setCustomHitTest 与继承 maplite::Interaction 实现自定义点击捕获
---

# INT-06：自定义命中测试与自定义交互

- **REQ 编号**：`INT-06`
- **核心头文件**：`maplite/layer/BaseLayer.h`、`maplite/interaction/Interaction.h`

```cpp
vectorLayer->setCustomHitTest([](const maplite::Feature& f, const maplite::Coordinate& c, double tol) {
    return f.geometry() && f.geometry()->extent().center().distance2D(c) <= tol * 2.0;
});
```
