---
title: 高级功能 06：3D Tiles 1.0/1.1 与星空交互
description: 实战本地与在线 3D Tiles 加载、请求头鉴权、局部 ENU 与球面模式切换、LOD/内存预算调优及星空天体交互
---

# 高级功能 06：3D Tiles 1.0/1.1 与星空交互

- **阶段**：高级功能
- **核心头文件**：`maplite/qt/MapWidget.h`、`maplite/source/Tiles3D/Tile3DSource.h`、`maplite/layer/BaseLayer.h`
- **对应示例**：`examples/05_3d_terrain_models/main.cpp`

---

## 1. 效果截图

| 2D 倾斜 ENU 模式 | 3D 球面模式 |
| :---: | :---: |
| ![3D Tiles 2D ENU 模式](../images/tiles3d_2d.png) | ![3D Tiles 3D 球面模式](../images/tiles3d_3d.png) |

## 2. 先连接信号，再加载本地或在线 3D Tiles

> **重要**：本地 `tileset.json` 可能在 `load3DTiles()` 调用期间**同步**读取并发出 `tiles3DLoaded` 信号（见 `src/source/Tiles3D/Tile3DSource.cpp`）。因此务必**先连接信号，再调用 `load3DTiles()`**，以免丢失通知。

```cpp
// 1. 先连接加载与拾取信号
QObject::connect(mapWidget, &maplite::qt::MapWidget::tiles3DLoaded,
                 [](const QString& url, int tileCount) {
                     qDebug() << "3D Tiles 加载完成:" << url << "瓦片数:" << tileCount;
                 });
QObject::connect(mapWidget, &maplite::qt::MapWidget::tiles3DLoadFailed,
                 [](const QString& err) {
                     qWarning() << "3D Tiles 加载失败:" << err;
                 });
QObject::connect(mapWidget, &maplite::qt::MapWidget::tiles3DClicked,
                 [](const QString& layerId, const QString& tileId, double lon, double lat, double elev) {
                     qDebug() << "拾取:" << layerId << tileId << lon << lat << elev;
                 });

// 2. 加载本地 3D Tiles
const bool localOk = mapWidget->load3DTiles(
    QStringLiteral("assets/tiles3d/demo/tileset.json"), 116.40, 39.90);
if (!localOk) {
    qWarning() << "启动本地 3D Tiles 加载失败";
}

// 3. （可选）加载在线 Cesium 示例或私有服务（传自定义请求头）
QHash<QString, QString> headers;
// headers.insert(QStringLiteral("Authorization"), QStringLiteral("Bearer YOUR_TOKEN"));
const bool onlineOk = mapWidget->load3DTiles(
    QStringLiteral("https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json"),
    qQNaN(), qQNaN(), headers);
if (!onlineOk) {
    qWarning() << "启动在线 3D Tiles 加载失败";
}
```

## 2. LOD、缓存与内存预算调优

> 当场景中存在多个 3D Tiles 图层时，`mapWidget->map()->tile3DLayer()` 仅返回**第一个**匹配图层（见 `src/core/Map.cpp`）。如需对全部或指定图层调优，请使用 `tile3DLayers()` 遍历。

```cpp
// 对全部已添加的 3D Tiles 图层及其数据源统一设置 LOD、预算、并发与缓存
for (const auto& layer : mapWidget->map()->tile3DLayers()) {
    layer->setMaxScreenSpaceError(16); // SSE 像素阈值，越小越精细
    layer->setMaxVisibleTiles(512);    // 单帧最大可见瓦片上限
    layer->setMemoryBudgetMB(256);     // 内存预算（MB）
    layer->setPointSize(2.0f);         // pnts 点云点大小
    layer->setPolygonOffsetEnabled(true);
    if (auto* src = layer->source()) {
        src->setDiskCacheEnabled(true);
        src->setMaxConcurrentRequests(12);
        src->setParseThreadCount(4);
        src->setRetryBackoff(500, 30000);
    }
}

// 提示：mapWidget->tile3DSource() 仅返回首个匹配图层的源（见 src/qt/MapWidget.cpp）
```

> 切换 `ViewMode::Mode2D` / `Mode3D` 时，`Tile3DLayer` 会自动在**局部 ENU**与**WGS84 椭球地球**放置模式间切换。

## 4. 启用 3D 星空背景与天体交互

![3D 星空背景渲染效果](../images/starfield_3d.png)

```cpp
mapWidget->setStarFieldEnabled(true);
mapWidget->setStarFieldInteractive(true);

QObject::connect(mapWidget, &maplite::qt::MapWidget::celestialClicked,
                 [](const QString& id, const QString& name, const QString& info) {
                     qDebug() << "点击天体:" << id << name << info;
                 });
```

## 4. 命令行截图与性能基准

```bash
# 离屏/手动渲染截图（可通过环境变量传入多行请求头）
MLQT_TILES3D_HEADERS="Authorization: Bearer TOKEN" \
  ./build-qt6/manual_3dtiles_render assets/tiles3d/demo/tileset.json out.png 3d 116.40 39.90 15 55

# 性能基准测试
./build-qt6/benchmark_3dtiles assets/tiles3d/demo/tileset.json 3d
```
