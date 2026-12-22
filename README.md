# MapLiteQt

轻量级纯原生 Qt（Qt 5/6 + OpenGL）二三维一体地图组件，基于 `QOpenGLWidget`，支持 OpenLayers 风格 API、XYZ/离线/矢量瓦片、底图重投影、多种要素符号样式渲染与编辑、绘制橡皮筋预览、倾斜地形 GPU 贴地矢量与 3D 模型。

仓库地址：[`xiantuteng/maplite-qt`](https://github.com/xiantuteng/maplite-qt)

## 环境要求

- CMake ≥ 3.16、Ninja、C++17 编译器
- **Qt 5.15+** 或 **Qt 6.x**（`Core` / `Gui` / `Widgets` / `Network` / `Sql` / `Test`；Qt 6 另需 `OpenGL` / `OpenGLWidgets`）
- 可选：GDAL、Assimp、PROJ、zlib

## 构建与测试

一键双版本验证（推荐）：

```bash
chmod +x scripts/verify_all.sh
./scripts/verify_all.sh
```

手动构建：

```bash
# Qt 6
cmake -S . -B build-qt6 -G Ninja -DMLQT_QT_VERSION=6 -DMLQT_BUILD_DEMO=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/qtbase;/opt/homebrew/opt/qttools"
cmake --build build-qt6
ctest --test-dir build-qt6 --output-on-failure

# Qt 5.15
cmake -S . -B build-qt5 -G Ninja -DMLQT_QT_VERSION=5 -DMLQT_BUILD_DEMO=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew/opt/qt@5"
cmake --build build-qt5
ctest --test-dir build-qt5 --output-on-failure
```

## 功能验证程序

| 程序 | 说明 |
| :--- | :--- |
| `demo-maplite-qt` | 交互式桌面 Demo：2D/3D、底图、投影、地形、模型、图层列表、显示倍率 |
| `test_functional_verification` | 离屏端到端功能验收（资产 / 离线瓦片 / MBTiles / MapWidget 工作流 / 重投影） |
| `test_hidpi_display` | HiDPI 验证（程序化/矢量瓦片分辨率、@2x 缓存隔离、显示倍率与屏幕空间标签） |
| Steps 1–9 单元测试 | 各模块配套 QtTest，经 CTest 汇总 |

### HiDPI / Retina 显示

- 工具栏“显示倍率”支持自动 / 100% / 125% / 150% / 200%；内容像素比取 `devicePixelRatio × 显示倍率`（限制 1..4）。
- 矢量瓦片与离线占位瓦片按内容像素比光栅化（256px → 512/768/1024px）；CARTO Voyager 在倍率 ≥150% 时请求 `@2x` 瓦片，并与 1x 分开缓存。
- 栅格底图按显示倍率的 `log2` 层级请求更低层级瓦片并放大，使底图注记更大；纹理开启 Mipmap 与各向异性过滤。
- “清晰文字”开启后，MVT 文字从位图剥离，改由 `QPainter` 在屏幕空间绘制（带避让与白色光晕，3D 模式同样可见）。
- 矢量瓦片磁盘缓存保存原始 PBF，切换像素比时按新倍率重新光栅化。

### 帧率显示

- 地图视图右上角实时显示当前帧率、帧耗时（ms）与最近 120 帧的帧率曲线（≥55 FPS 绿 / ≥30 FPS 黄 / 其余红）。
- 空闲暂停超过 0.5s 的间隔不计入统计；Demo 工具栏“帧率”复选框可开关该 HUD。

启动 Demo：

```bash
./build-qt6/demo-maplite-qt
```

## 实施进度

| 步骤 | 内容 | 状态 |
| :--- | :--- | :--- |
| 1 | CMake / QtCompat / 多投影 / TileGrid | 完成 |
| 2 | Geometry / Feature / Style / GeoJSON / VectorSource | 完成 |
| 3 | View / Map / Layers / LayerListModel | 完成 |
| 4 | XYZ / 离线目录 / MBTiles 瓦片源 | 完成 |
| 5 | TileReprojector / 底图重投影 | 完成 |
| 6 | MVT / VectorTile | 完成 |
| 7 | 地形 / TerrainMeshBuilder | 完成 |
| 8 | 3D 模型 / RayPicker | 完成 |
| 9 | MapCamera / MapRenderer / MapWidget | 完成 |
| 10 | Demo + Qt5/Qt6 双版本全量验证 | 完成 |

详细方案见 `docs/TECHNICAL_DESIGN.md`。
