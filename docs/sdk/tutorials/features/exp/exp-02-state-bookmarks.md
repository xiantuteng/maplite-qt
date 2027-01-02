---
title: EXP-02：状态持久化、URL 深链接与视角书签
description: 详解 saveState/restoreState、stateToUrlQuery/restoreFromUrlQuery 与书签文件持久化
---

# EXP-02：状态持久化、URL 深链接与视角书签

- **REQ 编号**：`EXP-02`
- **核心头文件**：`maplite/qt/MapWidget.h`

```cpp
QString err;
QJsonObject state = mapWidget->saveState();
if (!mapWidget->restoreState(state, &err)) qWarning() << err;

QString q = mapWidget->stateToUrlQuery();
if (!mapWidget->restoreFromUrlQuery(q, &err)) qWarning() << err;

if (mapWidget->addBookmark(QStringLiteral("home"))) {
    mapWidget->saveBookmarks(QStringLiteral("bookmarks.json"));
}
```
