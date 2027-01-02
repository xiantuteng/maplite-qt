---
title: INT-02：顶点编辑（吸附）与要素平移
description: 详解 ModifyInteraction（snapSource / snapTolerancePx）与 TranslateInteraction 交互编辑
---

# INT-02：顶点编辑（吸附）与要素平移

- **REQ 编号**：`INT-02`
- **核心头文件**：`maplite/interaction/Interaction.h`

```cpp
auto modify = std::make_shared<maplite::ModifyInteraction>(source);
modify->setTolerancePx(6.0);
modify->setSnapSource(source);
modify->setSnapTolerancePx(8.0);
mapWidget->map()->addInteraction(modify);

auto translate = std::make_shared<maplite::TranslateInteraction>(source);
mapWidget->map()->addInteraction(translate);
```
