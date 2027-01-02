---
title: 跨平台打包与常见问题
description: Windows / Linux / macOS 部署与打包规范，以及开发集成中的常见问题解答（FAQ）
---

# 跨平台打包与常见问题

## 1. 预编译发布包与系统要求

项目 GitHub Actions 工作流（`.github/workflows/build-demo.yml`）会在推送 `main` 或 `v*` 标签时自动构建多平台安装包并附带 `SHA256SUMS`：

| 平台 | 架构 | 产物格式 | 最低系统要求 |
| :--- | :--- | :--- | :--- |
| Windows | x86_64 | `.zip`（含 Qt 5.15.2 运行时 + OpenSSL 1.1.1w） | Windows 7 SP1+ |
| Linux | x86_64 / aarch64 | `.AppImage` / `.deb` / `.rpm` | Ubuntu 20.04+（glibc 2.31） |
| macOS | x86_64 / arm64 | `.zip`（ad-hoc 签名 `.app`） | macOS 15+ |

- 本地复现打包脚本：
  - **Linux**：`packaging/linux/build-linux.sh`
  - **macOS**：`QT_ROOT=<Qt路径> packaging/macos/build-macos.sh`
  - **Windows**：在 MSVC 环境中设置 `QT_ROOT=<Qt路径>` 后运行 `packaging/windows/build-windows.ps1`
- 资源目录定位：默认按可执行文件位置自动定位 `assets/`，也可通过环境变量 `MAPLITE_ASSETS_DIR` 覆盖。

---

## 2. 常见问题 FAQ

### Q1：macOS 启动应用时白屏或报 OpenGL 版本错误？
请确保在构造 `QApplication` **之前**设置 `QSurfaceFormat::setDefaultFormat(fmt)` 为 OpenGL **3.3 Core Profile**。参见[快速开始](./getting-started.md#_4-编写第一个地图应用)。

### Q2：Windows 下编译后界面中文显示为乱码？
请在 MSVC 编译选项中加入 `/utf-8`（根 `CMakeLists.txt` 与 `examples/CMakeLists.txt` 已自动配置）：
```cmake
if(MSVC)
    target_compile_options(YourTarget PRIVATE /utf-8)
endif()
```

### Q3：Windows Qt 5 环境下无法加载 HTTPS 在线地图？
请确保可执行文件目录附带 OpenSSL 1.1 的 `libssl-1_1-x64.dll` 与 `libcrypto-1_1-x64.dll`，供 Qt 5 OpenSSL TLS 后端加载。

### Q4：没有网络时地图会一直空白吗？
不会。`XYZTileSource` 在断网或请求失败时会自动降级为内置程序化网格底图，同时保留指数退避重试队列，网络恢复后自动补齐瓦片。

### Q5：3D Tiles 提示不支持 `KHR_draco_mesh_compression`？
构建 SDK 时需安装 Draco 开发库并保持 `-DMLQT_ENABLE_DRACO=ON`（默认开启）。macOS 可通过 `brew install draco` 安装后重新运行 CMake 配置。

### Q6：如何为私有的在线 3D Tiles 服务添加 Token 或自定义请求头？
调用 `MapWidget::load3DTiles(url, anchorLon, anchorLat, headers)` 传入 `QHash<QString, QString>`（如 `{"Authorization", "Bearer ..."}`）；在命令行工具 `manual_3dtiles_render` 中可通过环境变量 `MLQT_TILES3D_HEADERS` 按行传入 `Name: Value`。

### Q7：在无图形界面的 Linux CI 服务器上如何运行单元测试？
设置 `QT_QPA_PLATFORM=offscreen` 运行 CTest（根 `CMakeLists.txt` 已自动为全部测试项配置该环境变量）。

### Q8：Windows ARM64 是否提供预编译包？
暂不提供。Qt 官方 Windows ARM64 套件不提供 `Qt6OpenGL`/`Qt6OpenGLWidgets`（Qt 5.15 亦无 ARM64 套件），且 Windows on ARM 缺少桌面 OpenGL 3.3 驱动。
