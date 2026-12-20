# QtOpenLayers

基于 Qt Widgets (`QOpenGLWidget`) 的 OpenLayers 风格 C++ 地图组件：2D/3D 双模式、XYZ/离线/矢量瓦片、底图重投影、地形与 3D 模型。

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
cmake -S . -B build-qt6 -G Ninja -DQTOL_QT_VERSION=6 -DQTOL_BUILD_DEMO=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/qtbase;/opt/homebrew/opt/qttools"
cmake --build build-qt6
ctest --test-dir build-qt6 --output-on-failure

# Qt 5.15
cmake -S . -B build-qt5 -G Ninja -DQTOL_QT_VERSION=5 -DQTOL_BUILD_DEMO=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew/opt/qt@5"
cmake --build build-qt5
ctest --test-dir build-qt5 --output-on-failure
```

## 功能验证程序

| 程序 | 说明 |
| :--- | :--- |
| `demo-qt-openlayers` | 交互式桌面 Demo：2D/3D、底图、投影、地形、模型、图层列表 |
| `test_functional_verification` | 离屏端到端功能验收（资产 / 离线瓦片 / MBTiles / MapWidget 工作流 / 重投影） |
| Steps 1–9 单元测试 | 各模块配套 QtTest，经 CTest 汇总 |

启动 Demo：

```bash
./build-qt6/demo-qt-openlayers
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
