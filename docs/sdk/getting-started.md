---
title: 快速开始
description: 在 5 分钟内完成 MapLiteQt SDK 环境准备、CMake 集成、构建验证与首个地图应用编写
---

# 快速开始

本章将引导你完成开发环境准备、将 MapLiteQt 集成到 CMake 工程，并运行第一个可交互的地图窗口。

---

## 1. 环境要求

### 必选依赖

| 组件 | 最低要求 | 说明 |
| :--- | :--- | :--- |
| 编译器 | C++17 | GCC 9+ / Clang 12+ / MSVC 2019 (v142+) |
| CMake | ≥ 3.16 | 推荐搭配 Ninja 生成器 |
| Qt | **Qt 5.15 LTS** 或 **Qt 6.x** | 需要 `Core`、`Gui`、`Widgets`、`Network`、`Sql`（SQLite）、`Test`；Qt 6 额外需要 `OpenGL`、`OpenGLWidgets` |
| zlib | 系统自带或包管理器安装 | 用于 gzip 压缩/解压矢量瓦片（MVT） |
| 图形驱动 | OpenGL 3.3 Core | 用于 `QOpenGLWidget` 统一二三维渲染 |

### 可选依赖

CMake 会自动探测以下可选库；缺失时 SDK 自动降级为内置纯 C++ 实现，不影响核心功能：

| 依赖 | 宏定义 | 启用后的增强能力 |
| :--- | :--- | :--- |
| **GDAL** | `MLQT_HAVE_GDAL=1` | 支持 GeoTIFF / DEM / HGT 等栅格地形文件 |
| **Assimp** | `MLQT_HAVE_ASSIMP=1` | 支持 `.glb/.gltf/.fbx/.stl/.dae` 等多种 3D 模型（缺失时内置 `.obj/.mtl` 解析器兜底） |
| **PROJ** | `MLQT_HAVE_PROJ=1` | 按 EPSG 代码扩展更多投影坐标系 |
| **Draco** | `MLQT_HAVE_DRACO=1` | 支持 3D Tiles 中 `KHR_draco_mesh_compression` 压缩网格解码（受 `-DMLQT_ENABLE_DRACO` 控制） |

---

## 2. 构建源码与运行测试

```bash
git clone https://github.com/xiantuteng/maplite-qt.git
cd maplite-qt
```

### 一键双版本验证（推荐）

```bash
chmod +x scripts/verify_all.sh
./scripts/verify_all.sh
```

### 手动构建（Qt 6 / Qt 5）

```bash
# Qt 6（以 macOS Homebrew 为例，Linux/Windows 请替换 CMAKE_PREFIX_PATH）
cmake -S . -B build-qt6 -G Ninja \
  -DMLQT_QT_VERSION=6 \
  -DMLQT_BUILD_DEMO=ON \
  -DMLQT_BUILD_TESTS=ON \
  -DMLQT_BUILD_EXAMPLES=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew;/opt/homebrew/opt/qtbase;/opt/homebrew/opt/qttools"
cmake --build build-qt6
ctest --test-dir build-qt6 --output-on-failure

# Qt 5.15
cmake -S . -B build-qt5 -G Ninja \
  -DMLQT_QT_VERSION=5 \
  -DMLQT_BUILD_DEMO=ON \
  -DMLQT_BUILD_TESTS=ON \
  -DCMAKE_PREFIX_PATH="/opt/homebrew/opt/qt@5"
cmake --build build-qt5
ctest --test-dir build-qt5 --output-on-failure
```

### CMake 关键选项

| 选项 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `MLQT_QT_VERSION` | `AUTO` | Qt 主版本选择：`AUTO` / `6` / `5` |
| `MLQT_BUILD_TESTS` | `ON` | 构建全部 QtTest 单元测试并注册到 CTest |
| `MLQT_BUILD_DEMO` | `ON` | 构建桌面综合示例 `demo-maplite-qt` 及 3D Tiles 辅助工具 |
| `MLQT_BUILD_EXAMPLES` | `OFF` | 构建 `examples/` 下的 6 个独立 SDK 使用示例 |
| `MLQT_ENABLE_DRACO` | `ON` | 检测到 Draco 库时启用 3D Tiles 网格压缩解码 |
| `MLQT_DEMO_MACOS_BUNDLE` | `OFF` | 将 Demo 构建为 macOS `.app` 应用包 |
| `MLQT_WIN7_COMPAT` | `OFF` | 定义 `WINVER=0x0601`，配合 Qt 5 兼容 Windows 7 SP1+ |

---

## 3. 集成到你的 CMake 工程

MapLiteQt 当前提供静态库目标 `MapLiteQt`（以及别名 `MapLiteQt::Core`、`maplite-qt`、`maplite`）。推荐通过 `add_subdirectory` 或 `FetchContent` 接入：

```cmake
cmake_minimum_required(VERSION 3.16)
project(MyMapApp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

# 关闭无需随业务工程编译的测试、Demo 与示例
set(MLQT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MLQT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
set(MLQT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

add_subdirectory(third_party/maplite-qt)

add_executable(MyMapApp main.cpp)
target_link_libraries(MyMapApp PRIVATE MapLiteQt::Core)

if(MSVC)
    target_compile_options(MyMapApp PRIVATE /utf-8)
endif()
```

> **提示**：由于 `MapLiteQt` 的 `PUBLIC` 链接属性已传播 Qt 与依赖头文件路径，你的应用只需链接 `MapLiteQt::Core`，即可直接 `#include "maplite/qt/MapWidget.h"`。

---

## 4. 编写第一个地图应用

下面是一段最小可运行代码，创建主窗口并嵌入 `MapWidget`：

```cpp
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QMainWindow>
#include <QSurfaceFormat>

int main(int argc, char* argv[])
{
    // 1. 兼容 Qt 5 的高分屏缩放设置（Qt 6 自动启用）
    maplite::qt::configureHighDpi();

    // 2. 在构造 QApplication 前声明 OpenGL 3.3 Core Profile（macOS 必需）
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("My First MapLiteQt App"));
    window.resize(1024, 700);

    // 3. 创建地图控件（断网或瓦片加载失败时自动降级为内置程序化离线底图）
    auto* mapWidget = new maplite::qt::MapWidget(&window);
    mapWidget->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OpenStreetMap));
    mapWidget->setCenterLon(116.3974);
    mapWidget->setCenterLat(39.9093);
    mapWidget->setZoom(11.0);

    window.setCentralWidget(mapWidget);
    window.show();
    return app.exec();
}
```

### 运行完整示例

如果你开启了 `-DMLQT_BUILD_EXAMPLES=ON`，可以直接运行包含工具栏、飞行动画与状态栏经纬度的示例程序：

```bash
cmake --build build-qt6 --target example_01_quickstart
./build-qt6/examples/example_01_quickstart
```

下一步建议阅读：[核心架构与设计原理](./architecture.md)。
