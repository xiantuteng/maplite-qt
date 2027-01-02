import { defineConfig } from 'vitepress'

export default defineConfig({
  lang: 'zh-CN',
  title: 'MapLiteQt SDK',
  description: '轻量级纯原生 Qt（Qt 5.15+ / Qt 6）+ OpenGL 3.3 Core 二三维一体地图引擎开发手册',
  themeConfig: {
    nav: [
      { text: '快速开始', link: '/getting-started' },
      { text: '分级教程', link: '/tutorials/' },
      { text: '开发指南', link: '/guides/map-and-view' },
      { text: 'API 速查', link: '/api-reference' },
      { text: '使用示例', link: '/examples' },
      { text: 'v0.3.1', link: '/changelog' }
    ],
    sidebar: [
      {
        text: '入门准备',
        items: [
          { text: 'SDK 概览', link: '/' },
          { text: '快速开始', link: '/getting-started' },
          { text: '核心架构与设计原理', link: '/architecture' }
        ]
      },
      {
        text: '分级教程',
        items: [
          { text: '教程总览', link: '/tutorials/' },
          {
            text: '快速入门',
            collapsed: false,
            items: [
              { text: '01. 环境搭建与第一个地图窗口', link: '/tutorials/01-quick-start/01-environment-and-first-map' },
              { text: '02. 视图控制、底图切换与飞行定位', link: '/tutorials/01-quick-start/02-view-and-basemap' },
              { text: '03. 添加首个点线面要素与点击弹窗', link: '/tutorials/01-quick-start/03-first-vector-and-popup' }
            ]
          },
          {
            text: '基础功能',
            collapsed: false,
            items: [
              { text: '01. 投影坐标变换与底图动态重投影', link: '/tutorials/02-basic/01-projection-and-reprojection' },
              { text: '02. 图层栈、图层面板与裁剪卷帘', link: '/tutorials/02-basic/02-layers-and-layer-panel' },
              { text: '03. 多源瓦片、离线包与 OGC 服务', link: '/tutorials/02-basic/03-tile-and-ogc-sources' },
              { text: '04. 矢量几何、多格式读写与符号样式', link: '/tutorials/02-basic/04-vector-formats-and-styles' },
              { text: '05. 交互、绘制橡皮筋、编辑与测量', link: '/tutorials/02-basic/05-interactions-and-editing' },
              { text: '06. 内置控件、Overlay 浮层与多图联动', link: '/tutorials/02-basic/06-controls-overlays-and-sync' },
              { text: '07. 导出出图、状态持久化与书签', link: '/tutorials/02-basic/07-export-state-and-bookmarks' }
            ]
          },
          {
            text: '高级功能',
            collapsed: false,
            items: [
              { text: '01. 自定义绘制图层深度教程', link: '/tutorials/03-advanced/01-custom-layers' },
              { text: '02. 样式表达式、Mapbox 样式与富文本注记', link: '/tutorials/03-advanced/02-expressions-mapbox-and-richtext' },
              { text: '点聚合（ClusterSource）', link: '/tutorials/03-advanced/cluster-source' },
              { text: '热力图（HeatmapLayer）', link: '/tutorials/03-advanced/heatmap-layer' },
              { text: '风场 / 矢量场（WindFieldLayer）', link: '/tutorials/03-advanced/wind-field-layer' },
              { text: 'GPU 批量点（GpuPointLayer）', link: '/tutorials/03-advanced/gpu-point-layer' },
              { text: '要素路径与逐帧动画（FeatureAnimator）', link: '/tutorials/03-advanced/feature-animator' },
              { text: '04. 栅格样式、山体阴影、STAC 与 Zarr 数据立方', link: '/tutorials/03-advanced/04-raster-style-stac-and-zarr' },
              { text: '05. 三维地形与 3D 模型（含格式差异）', link: '/tutorials/03-advanced/05-3d-terrain-and-models' },
              { text: '06. 3D Tiles 1.0/1.1 与星空交互', link: '/tutorials/03-advanced/06-3d-tiles-and-starfield' },
              { text: '07. HiDPI 优化、性能诊断与跨平台发布', link: '/tutorials/03-advanced/07-hidpi-performance-and-packaging' }
            ]
          }
        ]
      },
      {
        text: '开发指南（参数与格式参考）',
        items: [
          { text: '地图与视图', link: '/guides/map-and-view' },
          { text: '图层与数据源', link: '/guides/layers-and-sources' },
          { text: '矢量数据、格式与符号样式', link: '/guides/vector-and-styles' },
          { text: '交互、控件与浮层', link: '/guides/interactions-controls-overlays' },
          { text: '三维地形、模型与 3D Tiles', link: '/guides/3d-terrain-tiles' },
          { text: '导出、状态持久化与性能调优', link: '/guides/export-state-performance' }
        ]
      },
      {
        text: '参考与发布',
        items: [
          { text: 'API 速查手册', link: '/api-reference' },
          { text: '官方使用示例', link: '/examples' },
          { text: '跨平台打包与常见问题', link: '/deployment-and-faq' },
          { text: '版本更新日志', link: '/changelog' }
        ]
      }
    ],
    socialLinks: [
      { icon: 'github', link: 'https://github.com/xiantuteng/maplite-qt' }
    ],
    search: {
      provider: 'local'
    }
  }
})
