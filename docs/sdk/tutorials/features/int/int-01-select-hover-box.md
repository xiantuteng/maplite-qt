---
title: INT-01：选择、悬停与框选交互
description: 详解 SelectInteraction、HoverInteraction 与 BoxSelectInteraction 参数、信号与 weak_ptr 安全连接
---

# INT-01：选择、悬停与框选交互

- **REQ 编号**：`INT-01`
- **核心头文件**：`maplite/interaction/Interaction.h`

```cpp
auto select = std::make_shared<maplite::SelectInteraction>();
select->setTolerancePx(6.0);
mapWidget->map()->addInteraction(select);

std::weak_ptr<maplite::SelectInteraction> weakSel = select;
QObject::connect(select.get(), &maplite::SelectInteraction::selectionChanged,
                 mapWidget, [weakSel]() {
                     if (auto s = weakSel.lock()) {
                         qDebug() << "选中:" << s->selectedFeatures().size();
                     }
                 });
```
