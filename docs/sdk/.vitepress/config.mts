import { defineConfig } from 'vitepress'

export default defineConfig({
  lang: 'zh-CN',
  title: 'MapLiteQt SDK',
  description: '轻量级纯原生 Qt（Qt 5.15+ / Qt 6）+ OpenGL 3.3 Core 二三维一体地图引擎开发手册',
  themeConfig: {
    nav: [
      { text: '快速开始', link: '/getting-started' },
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
        text: '开发指南',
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
