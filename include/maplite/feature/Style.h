#pragma once

#include <QColor>
#include <QString>
#include <QVector>
#include <Qt>
#include <functional>
#include <optional>

namespace maplite {

class Feature;

namespace style {

struct Fill {
    QColor color = QColor(0, 0, 255, 64);
};

struct Stroke {
    QColor color = QColor(0, 0, 255, 200);
    float width = 1.5f;
    QVector<float> lineDash;
    Qt::PenCapStyle lineCap = Qt::RoundCap;
    Qt::PenJoinStyle lineJoin = Qt::RoundJoin;
};

struct CircleStyle {
    float radius = 6.0f;
    Fill fill;
    Stroke stroke;
};

struct RegularShapeStyle {
    int points = 4;
    float radius = 8.0f;
    float radius2 = 0.0f;
    float angle = 0.0f;
    Fill fill;
    Stroke stroke;
};

struct TextStyle {
    QString text;
    QColor color = Qt::black;
    float fontSize = 12.0f;
    QString fontFamily = QStringLiteral("Sans Serif");
};

struct Style {
    std::optional<Fill> fill = Fill{};
    std::optional<Stroke> stroke = Stroke{};
    std::optional<CircleStyle> circle;
    std::optional<TextStyle> text;
    /** 放在末尾以保持 `{fill, stroke, circle, text}` 四字段聚合初始化兼容。 */
    std::optional<RegularShapeStyle> regularShape;
};

using StyleFunction = std::function<Style(const Feature&, double resolution)>;

} // namespace style
} // namespace maplite
