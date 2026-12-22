#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/render/MapCamera.h"

#include <QImage>
#include <QMatrix4x4>
#include <QPainter>
#include <QPointF>
#include <QPolygonF>
#include <QSize>
#include <QVector>
#include <functional>

namespace maplite {

class Map;

namespace layer {
class VectorLayer;
}

namespace geom {
class Geometry;
}

namespace render {

/**
 * 地形高程采样回调：输入视图投影坐标，返回该点用于投影的 z（已乘高程夸张，
 * 与地形网格顶点 z 同一坐标系）。返回 false 时回退 z=0。
 */
using ElevationSampler = std::function<bool(const Coordinate&, double* outZ)>;

/** 屏幕空间矢量样式渲染上下文（2D / 倾斜 2D 视图）。 */
struct VectorStyleRenderContext {
    QMatrix4x4 mvp;
    Coordinate origin;
    QSize viewport;
    double resolution = 1.0;
    double viewRotation = 0.0; // 弧度；用于 rotateWithView
    /** 非空时按地形高程贴地绘制（点落在表面、线/面边界细分贴地、面片网格贴地）。 */
    ElevationSampler elevationSampler;
    /** 贴地细分步长（视图投影单位）；<=0 时按 resolution*8 自动计算。 */
    double drapeStep = 0.0;
    /** 世界循环副本的横向偏移（视图投影单位）；绘制重复世界时由渲染器设置。 */
    double worldOffsetX = 0.0;
};

/**
 * 要素图层样式渲染器（对标 OpenLayers ol/style 系列）。
 *
 * 使用 QPainter 在屏幕空间绘制，支持：
 * - 点：CircleStyle / RegularShapeStyle（圆、方、三角、菱形、五/六边形、星形、十字、X、Plus、通用多边形）/
 *       IconStyle（文件、qrc、data URI、QImage、着色、缩放、旋转、锚点、透明度）
 * - 线：Stroke（线宽、虚线 lineDash、dash 偏移、端点/连接、透明度）
 * - 面：Fill（纯色/纹理）、Stroke、洞、MultiPolygon、Circle 几何
 * - 注记：TextStyle（字体、填充、描边光晕、背景框、偏移、旋转、对齐、沿折线排布）
 * - 多样式叠加（Style[]）、要素/图层样式函数、图层组与 zIndex 排序、图层透明度
 */
class VectorStyleRenderer {
public:
    /** 绘制地图中所有可见矢量图层（按 zIndex 与图层组递归顺序）。 */
    static void paint(QPainter& painter, const Map& map, const MapCamera& camera);

    /** 带地形高程采样器的绘制；elevationSampler 为空时等价于平面渲染。 */
    static void paint(QPainter& painter, const Map& map, const MapCamera& camera,
                      ElevationSampler elevationSampler);

    /** 使用给定上下文绘制单个几何的单个样式。 */
    static void paintGeometry(QPainter& painter, const style::Style& style,
                              const geom::Geometry& geometry,
                              const VectorStyleRenderContext& ctx,
                              const Feature* feature = nullptr);

    /** 构建规则符号多边形（已应用 shape.rotation、shape.angle 与额外旋转并平移到 center）。 */
    static QPolygonF regularShapePolygon(const style::RegularShapeStyle& shape,
                                         const QPointF& center = QPointF(0.0, 0.0),
                                         double extraRotationRad = 0.0);

    /** 将图标样式解析为 QImage（不修改图标缓存，供测试与复用）；失败返回 false。 */
    static bool loadIconImage(const style::IconStyle& icon, QImage* out);

    /** 清空图标/QImage 缓存。 */
    static void clearImageCache();
    static int cachedImageCount();

    /** 将投影坐标（可选 z 高程）投影到屏幕逻辑像素；位于相机后方时返回 false。 */
    static bool projectPoint(const Coordinate& coord, const Coordinate& origin,
                             const QMatrix4x4& mvp, const QSize& viewport, QPointF* out,
                             double z = 0.0);
};

} // namespace render
} // namespace maplite
