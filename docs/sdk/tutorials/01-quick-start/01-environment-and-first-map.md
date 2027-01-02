---
title: 快速入门 01：环境搭建与第一个地图窗口
description: 从零完成 MapLiteQt CMake 集成、OpenGL 3.3 Core 初始化并运行第一个交互式地图窗口
---

# 快速入门 01：环境搭建与第一个地图窗口

- **阶段**：快速入门
- **预计耗时**：10 分钟
- **目标**：独立创建并运行一个嵌入 `maplite::qt::MapWidget` 的 Qt Widgets 窗口。

---

## 1. 环境检查清单

- **编译器**：支持 C++17（GCC 9+ / Clang 12+ / MSVC 2019+）
- **构建工具**：CMake ≥ 3.16、Ninja
- **Qt**：Qt 5.15 LTS 或 Qt 6.x（含 `Core`、`Gui`、`Widgets`、`Network`、`Sql`、`Test`；Qt 6 额外含 `OpenGL`、`OpenGLWidgets`）
- **必选库**：`zlib`（gzip 压缩/解压 MVT）
- **可选库**：`GDAL`、`Assimp`、`PROJ`、`Draco`（未安装时自动降级，不影响本教程）

---

## 2. 创建 CMake 工程

```cmake
cmake_minimum_required(VERSION 3.16)
project(FirstMap LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

set(MLQT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(MLQT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
set(MLQT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

add_subdirectory(third_party/maplite-qt)

add_executable(FirstMap main.cpp)
target_link_libraries(FirstMap PRIVATE MapLiteQt::Core)

if(MSVC)
    target_compile_options(FirstMap PRIVATE /utf-8)
endif()
```

---

## 3. 编写 `main.cpp`

```cpp
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QMainWindow>
#include <QSurfaceFormat>

int main(int argc, char* argv[])
{
    // 步骤 1：兼容 Qt 5 高分屏缩放（Qt 6 默认启用）
    maplite::qt::configureHighDpi();

    // 步骤 2：必须在构造 QApplication 前声明 OpenGL 3.3 Core Profile（macOS 必需）
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);

    // 步骤 3：创建主窗口与 MapWidget
    QMainWindow window;
    window.setWindowTitle(QStringLiteral("First MapLiteQt App"));
    window.resize(1024, 700);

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

---

## 4. 常见坑与排查

| 现象 | 原因 | 解决方法 |
| :--- | :--- | :--- |
| macOS 窗口白屏 / 上下文创建失败 | 未在 `QApplication` 之前设置 Core Profile | 确认 `QSurfaceFormat::setDefaultFormat(fmt)` 在 `QApplication app(...)` 之前 |
| Windows 中文乱码 | MSVC 未按 UTF-8 解析源码 | 在 `CMakeLists.txt` 中加入 `/utf-8` |
| 断网环境启动 | 在线底图超时 | 无需额外处理，SDK 会自动降级为内置程序化离线网格底图 |

## 5. 验收要点

- 窗口正常显示地图底图（在线或离线网格）；
- 可使用鼠标左键拖拽平移、滚轮缩放、右上角看到帧率 HUD。

下一步：[快速入门 02：视图控制、底图切换与飞行定位](./02-view-and-basemap.md)。
