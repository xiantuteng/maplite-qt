---
title: 基础功能 07：导出出图、状态持久化与书签
description: 掌握 PNG/JPEG/PDF/按比例尺出图、JSON 状态保存恢复、URL 深链接与视角书签持久化
---

# 基础功能 07：导出出图、状态持久化与书签

- **阶段**：基础功能
- **核心头文件**：`maplite/qt/MapWidget.h`
- **对应示例**：`examples/06_controls_export/main.cpp`

---

## 1. 导出图片、PDF 与按比例尺出图

> **控件叠加条件**：只有当 `includeControls == true` **且** 导出逻辑尺寸 `logicalSize` 为空或恰好等于 `mapWidget` 当前视口尺寸时，才会把内置控件绘制到导出图中（见 `src/qt/MapWidget.cpp`）。

```cpp
// 1. 离屏渲染为 QImage（pixelRatio=2.0 输出高分图；传 QSize() 可确保尺寸与视口一致以叠加控件）
QImage img = mapWidget->renderToImage(QSize(), /*pixelRatio=*/2.0, /*includeControls=*/true);
if (img.isNull()) {
    qWarning() << "离屏渲染返回空图像";
}

// 2. 直接保存为 PNG / JPEG（检查返回值）
if (!mapWidget->exportImage(QStringLiteral("map.png"), QSize(1280, 720), 1.0, false)) {
    qWarning() << "PNG 导出失败";
}

// 3. 导出为 PDF（默认 A4: 210 × 297 mm，150 DPI）
if (!mapWidget->exportPdf(QStringLiteral("map.pdf"), QSizeF(210.0, 297.0))) {
    qWarning() << "PDF 导出失败";
}

// 4. 按比例尺与 DPI 导出（例如 1:50000，300 DPI）
double res = maplite::qt::MapWidget::groundResolutionForScale(50000.0, 300.0);
Q_UNUSED(res);
if (!mapWidget->exportImageAtScale(QStringLiteral("map_50k.png"), 50000.0, 300.0)) {
    qWarning() << "按比例尺导出失败";
}
```

## 2. 保存与恢复视图状态（JSON / URL）

```cpp
QString error;

// JSON 状态对象
QJsonObject state = mapWidget->saveState();
if (!mapWidget->restoreState(state, &error)) {
    qWarning() << "恢复 JSON 状态失败:" << error;
}

// URL 查询参数串（便于分享与深链接）
QString query = mapWidget->stateToUrlQuery();
if (!mapWidget->restoreFromUrlQuery(query, &error)) {
    qWarning() << "恢复 URL 状态失败:" << error;
}
```

## 3. 视角书签管理与持久化

```cpp
if (!mapWidget->addBookmark(QStringLiteral("beijing-hq"))) {
    qWarning() << "添加书签失败";
}
QStringList names = mapWidget->bookmarks();

// 跳转书签
if (!mapWidget->gotoBookmark(QStringLiteral("beijing-hq"))) {
    qWarning() << "未找到书签 beijing-hq";
}

// 读写书签文件
QString err;
if (!mapWidget->saveBookmarks(QStringLiteral("bookmarks.json"))) {
    qWarning() << "保存书签失败";
}
if (!mapWidget->loadBookmarks(QStringLiteral("bookmarks.json"), &err)) {
    qWarning() << "加载书签失败:" << err;
}
```

## 4. 验收要点

- 导出的 PNG 在 `includeControls=true` 且尺寸等于视口时可包含控件；`exportPdf()` 固定不包含控件（`includeControls=false`）；
- 通过 `stateToUrlQuery()` 生成的字符串在 `restoreFromUrlQuery()` 后可精确还原中心、缩放与投影。
