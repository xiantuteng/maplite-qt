---
title: UI-04：多地图同步联动（MapSyncGroup）
description: 详解 MapSyncGroup 的防反馈循环同步机制与旋转/俯仰/投影同步开关
---

# UI-04：多地图同步联动（`MapSyncGroup`）

- **REQ 编号**：`UI-04`
- **核心头文件**：`maplite/qt/MapSyncGroup.h`

```cpp
auto* sync = new maplite::qt::MapSyncGroup(&window);
sync->addMap(leftMap);
sync->addMap(rightMap);
sync->setSyncRotation(true);
sync->setSyncPitch(true);
sync->setSyncProjection(true);
```
