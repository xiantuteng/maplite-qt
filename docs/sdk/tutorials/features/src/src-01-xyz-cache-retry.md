---
title: SRC-01：自定义瓦片源、缓存与指数退避重试
description: 详解 XYZTileSource URL 模板、自定义 URL 构建器、内存 LRU + MBTiles 磁盘缓存与指数退避重试策略
---

# SRC-01：自定义瓦片源、缓存与指数退避重试

- **REQ 编号**：`SRC-01`
- **核心头文件**：`maplite/source/XYZTileSource.h`

## 1. 实现原理

`XYZTileSource` 内部采用三级解析链路：**内存 LRU 缓存** → **本地 MBTiles 磁盘缓存** → **异步网络队列（并发上限 8）**。请求失败时按指数退避（默认 `500 ms` 起，上限 `30 s`）排队重试，并同步生成程序化占位底图保证不白屏。

## 2. 完整用法示例

```cpp
auto* src = new maplite::source::XYZTileSource(mapWidget);
src->setUrlTemplate(QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png"));
src->setRetryBackoff(/*initialMs=*/500, /*maxMs=*/30000);
src->setMemoryCacheCapacity(256);
src->setDiskCacheEnabled(true);
src->setCacheDirectory(QStringLiteral("/tmp/maplite-cache"));

// 可选：用自定义 URL 构建函数替代模板
src->setTileUrlBuilder([](const maplite::TileCoord& c) {
    return QStringLiteral("https://example.com/tiles/%1/%2/%3.png").arg(c.z).arg(c.x).arg(c.y);
});

// 预加载指定范围
src->preloadExtent(maplite::Extent::world3857(), 0, 2, 0.0);
```

## 3. 参数调优指南

| 方法 | 默认值 | 调优建议 |
| :--- | :--- | :--- |
| `setMemoryCacheCapacity(tiles)` | `256` | 大屏/高分屏可提高到 `512` |
| `setDiskCacheEnabled(bool)` | `true` | 弱网/反复浏览同一区域务必开启 |
| `setOfflineMode(bool)` | `false` | 内网无外网时开启，跳过网络超时等待 |
| `setRetryBackoff(initMs, maxMs)` | `500`, `30000` | 不稳定网络可适当增大上限避免刷屏重试 |
