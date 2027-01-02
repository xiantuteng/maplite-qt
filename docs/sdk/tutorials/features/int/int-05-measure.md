---
title: INT-05：平面与大地测距/测面
description: 详解 MeasureInteraction 的 MeasureMode::Distance/Area 与 geodesic 球面计算
---

# INT-05：平面与大地测距/测面

- **REQ 编号**：`INT-05`
- **核心头文件**：`maplite/interaction/Interaction.h`

```cpp
auto measure = std::make_shared<maplite::MeasureInteraction>();
measure->setMode(maplite::MeasureMode::Distance); // 或 Area
measure->setGeodesic(true);
mapWidget->map()->addInteraction(measure);

std::weak_ptr<maplite::MeasureInteraction> weakM = measure;
QObject::connect(measure.get(), &maplite::MeasureInteraction::measureChanged,
                 mapWidget, [weakM]() {
                     if (auto m = weakM.lock(); m && m->hasResult()) {
                         qDebug() << "测量结果:" << m->resultText();
                     }
                 });
```
