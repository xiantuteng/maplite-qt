# MapLiteQt

轻量级纯原生 Qt（Qt 5/6 + OpenGL）二三维一体地图组件，基于 `QOpenGLWidget`，支持 OpenLayers 风格 API、XYZ/离线/矢量瓦片、底图重投影、多种要素符号样式渲染与编辑、绘制橡皮筋预览、倾斜地形 GPU 贴地矢量与 3D 模型。

仓库地址：[`xiantuteng/maplite-qt`](https://github.com/xiantuteng/maplite-qt)

> **官方文档与示例**：[SDK 使用手册](docs/sdk/index.md) · [分级教程（入门/基础/高级）](docs/sdk/tutorials/index.md) · [快速开始](docs/sdk/getting-started.md) · [API 速查手册](docs/sdk/api-reference.md) · [独立示例工程](examples/README.md)

## 环境要求

- CMake ≥ 3.16、Ninja、C++17 编译器
- **Qt 5.15+** 或 **Qt 6.x**（`Core` / `Gui` / `Widgets` / `Network` / `Sql` / `Test`；Qt 6 另需 `OpenGL` / `OpenGLWidgets`）
- 可选：GDAL、Assimp、PROJ、zlib、Draco（启用 `KHR_draco_mesh_compression` 解码，macOS 可 `brew install draco`）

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

## 预编译示例程序（GitHub Actions）

工作流 [`.github/workflows/build-demo.yml`](.github/workflows/build-demo.yml) 在推送到 `main`、推送 `v*` 标签或手动触发 `workflow_dispatch` 时构建三平台示例程序 `demo-maplite-qt`，产物在 Actions 运行页的 Artifacts 中下载；推送 `v*` 标签时自动创建 GitHub Release 并附带全部安装包与 `SHA256SUMS`。

| 平台 | 架构 | 产物 | 最低系统要求 |
| :--- | :--- | :--- | :--- |
| Windows | x86_64 | `MapLiteQtDemo-<版本>-windows-x86_64.zip` | Windows 7 SP1+（Qt 5.15.2 + MSVC 2019 v142 运行时、OpenSSL 1.1.1w） |
| Linux | x86_64 | `.AppImage`、`.deb`、`.rpm` | Ubuntu 20.04+（glibc 2.31） |
| Linux | aarch64 | `.AppImage`、`.deb`、`.rpm` | Ubuntu 20.04 arm64+（glibc 2.31） |
| macOS | x86_64 | `MapLiteQtDemo-<版本>-macos-x86_64.zip`（`.app`） | macOS 15+ |
| macOS | arm64 | `MapLiteQtDemo-<版本>-macos-arm64.zip`（`.app`） | macOS 15+ |

- 安装包内置 Qt 运行时、平台插件与 `assets/` 示例数据；资源目录按可执行文件位置自动定位，也可用环境变量 `MAPLITE_ASSETS_DIR` 覆盖。
- Windows 示例以 MSVC `/utf-8` 编译，界面中文不再乱码；压缩包内附带 OpenSSL 1.1.1w 的 `libssl-1_1-x64.dll` 与 `libcrypto-1_1-x64.dll`，供 Qt 5 的 OpenSSL 后端加载 HTTPS 在线地图服务。
- Linux 包在 Debian 11（glibc 2.31、Qt 5.15.2）容器中构建，并随包附带 `libstdc++`/`libgcc_s`，兼容 Ubuntu 20.04 及以上；DEB/RPM 安装到 `/opt/maplite-qt`，注册 `/usr/bin/demo-maplite-qt` 与桌面入口。
- 发布包不启用 GDAL/Assimp/PROJ/Draco 等可选依赖，保持开箱即用；如需启用可在本地构建时传入对应选项。
- Windows ARM64 未生成：Qt 官方 Windows ARM64 套件不提供 `Qt6OpenGL`/`Qt6OpenGLWidgets`，Windows on ARM 也没有可用的桌面 OpenGL 3.3 驱动，无法运行依赖 OpenGL 3.3 Core 的 `QOpenGLWidget`（Qt 5.15 官方亦无 Windows ARM64 套件）；按需求“不涉及 ARM64 则不生成”处理。
- macOS 产物为已做 ad-hoc 签名的 `.app`（`LSMinimumSystemVersion=15.0`），解压后直接运行。因 GitHub 托管 macOS arm64 运行器容量受限，arm64 产物使用 Qt 通用框架在 macOS 15 Intel 运行器上交叉构建，并校验 Mach-O 架构、最低系统版本与代码签名；x86_64 产物在原生 Intel 运行器上额外执行离屏启动冒烟测试。
- 本地复现打包：Linux 执行 `packaging/linux/build-linux.sh`（Debian 11/Ubuntu 20.04 容器），macOS 执行 `QT_ROOT=<Qt> packaging/macos/build-macos.sh`，Windows 在已初始化 MSVC 环境的终端中设置 `QT_ROOT=<Qt>` 后执行 `packaging/windows/build-windows.ps1`。

## 预编译 SDK 二进制包（GitHub Actions）

工作流 [`.github/workflows/build-sdk.yml`](.github/workflows/build-sdk.yml) 在推送 `v*` 标签或手动触发 `workflow_dispatch` 时构建静态库 SDK（含 `include/` 头文件、`lib/` 静态库与 `lib/cmake/MapLiteQt/` CMake 配置），并在推送 `v*` 标签时将全部压缩包及 `SHA256SUMS-SDK` 附加到对应的 GitHub Release。

| 平台 | 架构 | 编译器 / 工具链 | Qt LTS 版本 | 产物命名 |
| :--- | :--- | :--- | :--- | :--- |
| Windows | x86_64 | VS2019 (v142) | 5.15.2、6.2.4、6.5.3 | `MapLiteQt-SDK-<版本>-windows-x86_64-vs2019-qt<Qt>.zip` |
| Windows | x86_64 | VS2022 (v143) | 5.15.2、6.2.4、6.5.3、6.8.3、6.12.0 | `MapLiteQt-SDK-<版本>-windows-x86_64-vs2022-qt<Qt>.zip` |
| Windows | x86_64 | VS2026 (VS 18) | 5.15.2、6.2.4、6.5.3、6.8.3、6.12.0 | `MapLiteQt-SDK-<版本>-windows-x86_64-vs2026-qt<Qt>.zip` |
| Windows | arm64 | VS2022 / VS2026 | 6.8.3、6.12.0 | `MapLiteQt-SDK-<版本>-windows-arm64-<vs2022\|vs2026>-qt<Qt>.zip` |
| Linux | x86_64 | GCC | 5.15.2、6.2.4、6.5.3、6.8.3、6.12.0 | `MapLiteQt-SDK-<版本>-linux-x86_64-qt<Qt>.tar.gz` |
| Linux | aarch64 | GCC | 5.15.2、6.2.4、6.8.3、6.12.0 | `MapLiteQt-SDK-<版本>-linux-aarch64-qt<Qt>.tar.gz` |
| macOS | x86_64 | AppleClang | 5.15.2、6.2.4、6.5.3、6.8.3、6.12.0 | `MapLiteQt-SDK-<版本>-macos-x86_64-qt<Qt>.tar.gz` |
| macOS | arm64 | AppleClang | 6.2.4、6.5.3、6.8.3、6.12.0 | `MapLiteQt-SDK-<版本>-macos-arm64-qt<Qt>.tar.gz` |

说明：
- **缺失的官方组合**：Qt 官方在 6.8 之前不提供 Windows ARM64 预编译套件且 6.8+ 不再提供 MSVC 2019 套件；`aqtinstall` 在 6.7 之前不提供 Linux ARM64 预编译套件（Qt 5.15.2 使用 Debian 11 apt、Qt 6.2.4 使用 Ubuntu 22.04 apt 补齐，Qt 6.5.3 暂无官方 ARM64 预编译包）；macOS Qt 5.15.2 官方仅提供 `x86_64`。
- **Windows 静态 zlib**：Windows SDK 包内已随附编译好的静态 zlib 头文件与 `.lib`，下游工程无需单独安装 zlib。
- **CMake 集成示例**：

```cmake
cmake_minimum_required(VERSION 3.16)
project(MyMapApp LANGUAGES CXX)

find_package(MapLiteQt REQUIRED)
add_executable(MyMapApp main.cpp)
target_link_libraries(MyMapApp PRIVATE MapLiteQt::Core)
```

配置时将解压后的 SDK 目录加入 `CMAKE_PREFIX_PATH`（例如 `-DCMAKE_PREFIX_PATH="<Qt>;<MapLiteQt-SDK>"`）。

- 本地复现 SDK 打包：
  - Linux：`QT_VERSION=6.8.3 [QT_ROOT=<Qt>] packaging/sdk/build-sdk-linux.sh`
  - macOS：`QT_ROOT=<Qt> QT_VERSION=6.8.3 packaging/sdk/build-sdk-macos.sh`
  - Windows：`QT_ROOT=<Qt> QT_VERSION=6.8.3 COMPILER_TAG=vs2022 packaging/sdk/build-sdk-windows.ps1`

## 功能验证程序

| 程序 | 说明 |
| :--- | :--- |
| `demo-maplite-qt` | 交互式桌面 Demo：左侧 SDK 功能演示面板（分组/折叠/搜索），右侧图层面板（显隐/重命名/透明度/顺序/删除），中央二三维地图 |
| `test_functional_verification` | 离屏端到端功能验收（资产 / 离线瓦片 / MBTiles / MapWidget 工作流 / 重投影） |
| `test_hidpi_display` | HiDPI 验证（程序化/矢量瓦片分辨率、@2x 缓存隔离、显示倍率与屏幕空间标签） |
| `test_3dtiles` | 3D Tiles 解析/遍历/本地与在线服务验证（`MLQT_TEST_ONLINE=1` 启用在线用例） |
| `manual_3dtiles_render` | 3D Tiles 手动渲染/截图验证工具（支持本地与在线服务、2D 倾斜/3D 球面） |
| `benchmark_3dtiles` | 3D Tiles 性能基准（在线/本地加载耗时、渲染帧耗时/FPS、瓦片树遍历耗时） |
| Steps 1–9 单元测试 | 各模块配套 QtTest，经 CTest 汇总 |

### HiDPI / Retina 显示

- 左侧“快速控制”的“显示倍率”支持自动 / 100% / 125% / 150% / 200%；内容像素比取 `devicePixelRatio × 显示倍率`（限制 1..4）。
- 矢量瓦片与离线占位瓦片按内容像素比光栅化（256px → 512/768/1024px）；CARTO Voyager 在倍率 ≥150% 时请求 `@2x` 瓦片，并与 1x 分开缓存。
- 栅格底图按显示倍率的 `log2` 层级请求更低层级瓦片并放大，使底图注记更大；纹理开启 Mipmap 与各向异性过滤。
- “清晰文字”开启后，MVT 文字从位图剥离，改由 `QPainter` 在屏幕空间绘制（带避让与白色光晕，3D 模式同样可见）。
- 矢量瓦片磁盘缓存保存原始 PBF，切换像素比时按新倍率重新光栅化。

### 3D Tiles（3D Tiles 1.0/1.1 常用子集）

- 支持 `tileset.json`（显式树、`box`/`sphere`/`region` 包围体、tile `transform`、`refine` ADD/REPLACE、外部 tileset）以及 `b3dm` / `i3dm` / `pnts` / `cmpt` / GLB/glTF 内容；
- 支持本地 `tileset.json` 与在线 HTTP(S) 服务（可配置 token/headers/磁盘缓存/失败退避重试），内置轻量 GLB/glTF 解析器（baseColor、纹理、alphaMode、doubleSided、顶点色、节点变换、`asset.gltfUpAxis` Y/Z、外部图片/缓冲并发预取），不要求 Assimp；检测到 Draco 时支持 `KHR_draco_mesh_compression`，未检测到时给出明确错误；
- 基于几何误差的屏幕空间误差（SSE）LOD 遍历、父瓦片占位、视锥裁剪、异步解析与每帧上传预算、GPU/CPU 缓存 LRU 淘汰；
- 稳定性：可见及请求中的瓦片会被固定，内存预算淘汰不会回收正在显示的瓦片（避免密集城区“淘汰-重载”循环闪烁）；加载期间 `REPLACE` 父瓦片以 placeholder 保留（填住未加载子区域），先以 `glPolygonOffset(2,2)` 绘制，子瓦片随后正常绘制覆盖，全部子节点完整后才移除父瓦片，避免空洞闪烁与父子 z-fighting；
- **局部 ENU 模式**（2D 倾斜视图，EPSG:3857，复用现有 `MapCamera` RTE 与地形深度）与 **球面 3D 模式**（WGS84 椭球地球 + `GlobeCamera`，ECEF/a 场景坐标），切换 2D/3D 时自动切换放置模式；
- 支持图层显隐/透明度、3D 拾取（`tiles3DClicked`）与 3D 模式下光标/点击经纬度修正；
- 免费在线示例服务（无需 token）：
  `https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json`；
- 本地演示数据：`assets/tiles3d/demo/tileset.json`（带纹理的建筑盒体）；
- 左侧“三维与地球”分组提供本地 3D Tiles、在线 Cesium 示例、自定义 URL 与请求头（`MLQT_TILES3D_HEADERS` 环境变量或对话框按行传入 `Name: Value`，例如 Authorization/Cookie）以及清除功能；加载完成后自动定位到根节点中心；
- API：`MapWidget::load3DTiles(urlOrLocalPath, anchorLon, anchorLat, headers)`；
- 测试：`test_3dtiles`（Ecef/ENU、tileset/b3dm/i3dm/pnts/cmpt/GLB 解析、外部 tileset、SSE 遍历、本地加载；设置 `MLQT_TEST_ONLINE=1` 可运行在线服务用例）；
- 手动渲染验证：`./build-qt6/manual_3dtiles_render <url或本地路径> <输出png> [2d|3d] [lon lat zoom pitch]`（请求头通过 `MLQT_TILES3D_HEADERS` 环境变量按行传入）；
- 性能基准：`./build-qt6/benchmark_3dtiles [url或本地路径] [3d]`（输出加载耗时、平均帧耗时/FPS、遍历耗时、GPU 缓存占用）。

### 帧率显示

- 地图视图右上角实时显示当前帧率、帧耗时（ms）与最近 120 帧的帧率曲线（≥55 FPS 绿 / ≥30 FPS 黄 / 其余红）。
- 空闲暂停超过 0.5s 的间隔不计入统计；左侧“快速控制”的“帧率 HUD”复选框可开关该 HUD。

### Demo 界面结构

- **左侧「SDK 功能演示」面板**：顶部为快速控制（2D/3D、底图、投影、显示倍率、高程夸张、在线高程、磁盘缓存等）；下方按领域分组展示全部 SDK 能力：视图与投影、图层与渲染、数据源与服务、栅格与影像、数据与格式、样式与注记、要素符号与绘制、交互与编辑、控件与浮层、导出与状态、三维与地球。分组可折叠，搜索框可按名称或 REQ 编号（如 `LAYER-02`、`STYLE`）过滤。
- **用法提示与退出机制**：每个演示按钮的悬停提示与「用法提示」框均包含操作步骤；点击演示后，左侧提示框会显示当前演示名称与用法，并提供「退出演示」「全部退出」按钮以及当前演示按钮高亮。进入测量、编辑、绘制、卷帘/放大镜、图层裁剪、样式覆盖、三维地形/模型/3D Tiles、星空模式、浮层/控件/全屏等模式后，退出会移除示例图层/交互/浮层并恢复演示前的视图、投影、底图或三维设置；同组互斥交互（选择/编辑/测量/自定义点击）会自动切换，避免叠加冲突。`STYLE-DRAW` 可一键退出绘制模式。
- **右侧「图层」面板**：实时列出地图图层，支持勾选显隐、双击重命名、选中后调整透明度、上移/下移（zIndex）、删除以及一键清理 `example-*` 示例图层。面板包含 BaseLayer 类型、ID、zIndex 与透明度信息。
- **能力覆盖**：`VIEW-01..05`、`LAYER-01..07`、`SRC-01..07`、`RAS-01..07`、`DATA-01..04`、`STYLE-01..06`、`INT-01..06`、`UI-01..05`、`EXP-01..02` 共 52 项 REQ 能力全部可交互演示，另含图层组（LayerGroup）、离线目录/MBTiles、三维地形/模型/3D Tiles、星空与星系交互等扩展能力。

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
| 11 | 3D Tiles（解析/异步加载/LOD/渲染/图层/拾取/在线服务） | 完成 |

详细方案见 `docs/TECHNICAL_DESIGN.md`。
