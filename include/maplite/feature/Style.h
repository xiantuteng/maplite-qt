#pragma once

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <Qt>
#include <functional>
#include <optional>

namespace maplite {

class Feature;

namespace style {

/** 渐变填充色标。 */
struct GradientStop {
    double offset = 0.0;
    QColor color;
};

/** 填充样式：纯色、纹理图案或线性/径向渐变（REQ-STYLE-02）。 */
struct Fill {
    QColor color = QColor(0, 0, 255, 64);
    /** 可选的图案图片（纹理填充，类似 OpenLayers CanvasPattern）。 */
    QImage pattern;
    /** 渐变停止点（非空时优先于 pattern/color）；坐标使用 objectBoundingMode 归一化 0..1。 */
    QVector<GradientStop> gradientStops;
    enum class GradientType { Linear = 0, Radial };
    GradientType gradientType = GradientType::Linear;
    QPointF gradientStart{0.0, 0.0};
    QPointF gradientEnd{1.0, 1.0};
};

/** 描边样式：线宽、虚线（像素长度）、端点/连接样式。 */
struct Stroke {
    QColor color = QColor(0, 0, 255, 200);
    float width = 1.5f;
    QVector<float> lineDash;
    Qt::PenCapStyle lineCap = Qt::RoundCap;
    Qt::PenJoinStyle lineJoin = Qt::RoundJoin;
    float lineDashOffset = 0.0f;
    float miterLimit = 10.0f;
};

/** 圆形点符号。 */
struct CircleStyle {
    float radius = 6.0f;
    Fill fill;
    Stroke stroke;
    QPointF displacement;
    float opacity = 1.0f;
};

/** 规则/预置点符号类型。Polygon 使用 points/radius/radius2/angle 通用参数。 */
enum class RegularShapeType {
    Polygon = 0,
    Circle,
    Square,
    Triangle,
    Diamond,
    Pentagon,
    Hexagon,
    Star,
    Cross,
    X,
    Plus,
};

/**
 * 规则点符号：默认按 OpenLayers RegularShape 的 points/radius/radius2/angle 绘制；
 * 也可通过 shape 指定常见预置符号（方形、三角、菱形、五/六边形、星形、十字、X 等）。
 */
struct RegularShapeStyle {
    int points = 4;
    float radius = 8.0f;
    float radius2 = 0.0f;
    float angle = 0.0f;
    Fill fill;
    Stroke stroke;
    RegularShapeType shape = RegularShapeType::Polygon;
    float rotation = 0.0f;
    bool rotateWithView = false;
    QPointF displacement;
    float opacity = 1.0f;
    float scale = 1.0f;
};

/** 图标/图片符号（支持文件、Qt 资源、data URI 或直接传入 QImage）。 */
struct IconStyle {
    QString src;
    QImage image;
    float scale = 1.0f;
    float opacity = 1.0f;
    /** 旋转弧度（顺时针为正，与 OpenLayers Icon 一致）。 */
    double rotation = 0.0;
    bool rotateWithView = false;
    /** 有效时对图标做单色着色（保留透明通道）。 */
    QColor color;
    QPointF anchor{0.5, 0.5};
    enum class AnchorUnits {
        Fraction = 0,
        Pixels,
    };
    AnchorUnits anchorXUnits = AnchorUnits::Fraction;
    AnchorUnits anchorYUnits = AnchorUnits::Fraction;
    QPointF displacement;
    /** 可选的逻辑尺寸覆盖（未设置时使用图片像素尺寸 / devicePixelRatio）。 */
    QSizeF imgSize;
    // ---- 图标增强（REQ-STYLE-02）------------------------------------------
    /** 归一化裁切区域（0..1，基于原图宽高；空矩形表示整图），用于精灵表/图标裁切。 */
    QRectF crop;
    /** 反色滤镜。 */
    bool invert = false;
    /** 灰度滤镜。 */
    bool grayscale = false;
    /** 亮度调整（-1..1，正值变亮）。 */
    float brightness = 0.0f;
    /** 对比度调整（-1..1，正值增强）。 */
    float contrast = 0.0f;
};

/** 文字对齐方式（水平）。 */
enum class TextAlign {
    Left = 0,
    Center,
    Right,
    Start,
    End,
};

/** 文字基线（垂直）。 */
enum class TextBaseline {
    Top = 0,
    Middle,
    Bottom,
    Alphabetic,
    Hanging,
    Ideographic,
};

/** 文字排布方式：普通点标注，或沿折线排布。 */
enum class TextPlacement {
    Point = 0,
    LineString,
};

/** 文字样式：兼容旧字段 color/fontSize/fontFamily，并支持填充、描边光晕、背景与偏移旋转。 */
struct TextStyle {
    QString text;
    QColor color = Qt::black;
    float fontSize = 12.0f;
    QString fontFamily = QStringLiteral("Sans Serif");
    bool bold = false;
    bool italic = false;
    /** 文字填充（设置后覆盖 color）。 */
    std::optional<Fill> fill;
    /** 文字描边/光晕。 */
    std::optional<Stroke> stroke;
    /** 文字背景填充与描边。 */
    std::optional<Fill> backgroundFill;
    std::optional<Stroke> backgroundStroke;
    QSizeF padding;
    double offsetX = 0.0;
    double offsetY = 0.0;
    double rotation = 0.0;
    bool rotateWithView = false;
    float scale = 1.0f;
    TextAlign textAlign = TextAlign::Center;
    TextBaseline textBaseline = TextBaseline::Middle;
    TextPlacement placement = TextPlacement::Point;
    double maxAngle = 0.0;
    bool overflow = false;
};

/** 单个要素的绘制样式；可同时包含面填充、线描边与一种点符号。 */
struct Style {
    std::optional<Fill> fill = Fill{};
    std::optional<Stroke> stroke = Stroke{};
    std::optional<CircleStyle> circle;
    std::optional<TextStyle> text;
    /** 放在末尾以保持 `{fill, stroke, circle, text}` 四字段聚合初始化兼容。 */
    std::optional<RegularShapeStyle> regularShape;
    std::optional<IconStyle> icon;
    float zIndex = 0.0f;
};

using StyleList = QVector<Style>;
using StyleFunction = std::function<Style(const Feature&, double resolution)>;
/** 返回多个样式（类似 OpenLayers 样式函数返回 Style[]）。 */
using MultiStyleFunction = std::function<StyleList(const Feature&, double resolution)>;

} // namespace style
} // namespace maplite
