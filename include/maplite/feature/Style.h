#pragma once

#include <QColor>
#include <QString>
#include <optional>

namespace maplite {
namespace style {

struct Fill {
    QColor color = QColor(0, 0, 255, 64);
};

struct Stroke {
    QColor color = QColor(0, 0, 255, 200);
    float width = 1.5f;
};

struct CircleStyle {
    float radius = 6.0f;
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
};

} // namespace style
} // namespace maplite
