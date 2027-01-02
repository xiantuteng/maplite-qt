# MapLiteQt SDK 使用示例

本目录包含 6 个独立、精简、可直接编译运行的 C++17 / Qt 示例工程，覆盖 MapLiteQt SDK 的核心能力。每个示例均保持最小依赖，方便直接复制到你的业务项目中参考使用。

## 示例清单

| 编号 | 目录 | 可执行目标 | 涵盖能力 |
| :--- | :--- | :--- | :--- |
| 01 | `01_quickstart/` | `example_01_quickstart` | 最小地图窗口、OpenGL 3.3 Core 初始化、底图预设切换、飞行动画、状态栏经纬度 |
| 02 | `02_vector_styles/` | `example_02_vector_styles` | 点/线/面矢量要素、圆形/星形符号、虚线、渐变填充、文字光晕、动态样式函数、运行时修改样式、GeoJSON 加载 |
| 03 | `03_interactions_edit/` | `example_03_interactions_edit` | 选择、折线/多边形绘制橡皮筋、顶点编辑、整体平移、大地测距/测面 |
| 04 | `04_layers_offline/` | `example_04_layers_offline` | `LayerListModel` 图层管理面板、点聚合（`ClusterSource`）、热力图（`HeatmapLayer`）、GPU 批量点（`GpuPointLayer`）、卷帘对比 |
| 05 | `05_3d_terrain_models/` | `example_05_3d_terrain_models` | 2D/3D 切换、本地 DEM（`.asc`）加载、3D 模型（`.obj`）加载与拾取、本地 3D Tiles、星空背景 |
| 06 | `06_controls_export/` | `example_06_controls_export` | 内置地图控件、地理坐标弹窗 `Overlay`、双地图联动 `MapSyncGroup`、书签、URL 状态串、导出 PNG/PDF |

## 构建与运行

从仓库根目录使用 CMake 开启 `-DMLQT_BUILD_EXAMPLES=ON`：

```bash
# Qt 6（macOS Homebrew 示例）
cmake -S . -B build-qt6 -G Ninja -DMLQT_QT_VERSION=6 -DMLQT_BUILD_EXAMPLES=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/qtbase;/opt/homebrew/opt/qttools"
cmake --build build-qt6 --target \
  example_01_quickstart \
  example_02_vector_styles \
  example_03_interactions_edit \
  example_04_layers_offline \
  example_05_3d_terrain_models \
  example_06_controls_export

# 运行任意示例
./build-qt6/examples/example_01_quickstart
```

> 提示：如需离线验证全部 52 项交互演示，也可以直接运行桌面综合 Demo：`./build-qt6/demo-maplite-qt`。
