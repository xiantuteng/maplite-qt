---
title: 版本更新日志
description: MapLiteQt SDK 正式发布版本变更记录
---

# 版本更新日志

## v0.3.1

- 修复 Linux 打包遗漏 OpenSSL 1.1 运行库的问题，随包附带以确保 HTTPS 在线服务可用。
- 修复 CI 包校验阶段 `dpkg-deb | grep -q` 触发 SIGPIPE 误报的问题。

## v0.3.0

- 优化 Linux 打包策略，不再随包附带 `libstdc++` / `libgcc_s`，提升与现代发行版的兼容性。

## v0.2.0

- 新增图形编辑与样式修改示例，完善顶点编辑交互（`ModifyInteraction`）。
- 为全部 SDK 示例补充操作用法提示与退出恢复机制。
- 修复 MSVC 下局部结构体默认成员初始化无法解析命名空间类型的问题。

## v0.1.0

- 首个完整二三维一体地图引擎发布版本：
  - Qt 5.15 / Qt 6 双版本兼容与 OpenGL 3.3 Core 统一渲染管线；
  - 在线/离线瓦片、MBTiles、动态底图重投影、矢量瓦片 MVT v2.1 与 HiDPI 屏幕空间清晰标签；
  - 地形（ASC / PNG-Terrarium / 在线高程 / GDAL）、3D 模型（Assimp / OBJ）与 3D Tiles 1.0/1.1；
  - 优化瓦片淡入与交互/飞行帧率稳定性；
  - 支持 Windows / Linux / macOS（含 x86_64 与 arm64）自动化构建与发布。
