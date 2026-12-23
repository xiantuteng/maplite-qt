#pragma once

#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"

#include <QJsonValue>
#include <QString>
#include <QVariant>
#include <functional>

namespace maplite {
namespace style {

/**
 * 声明式样式表达式引擎（REQ-STYLE-01，Mapbox/OpenLayers 风格子集）。
 * 支持 JSON 数组表达式：["get","prop"]、["has","prop"]、["geometry-type"]、
 * ["zoom"]、["resolution"]、["==",a,b]、["!=",a,b]、["<",a,b]、["<=",a,b]、
 * [">",a,b]、[">=",a,b]、["all",...]、["any",...]、["!",a]、
 * ["+",a,b]、["-",a,b]、["*",a,b]、["/",a,b]、["%",a,b]、
 * ["concat",...]、["to-string",a]、["to-number",a]、["to-color",a]、
 * ["case",cond,then,...,fallback]、["coalesce",...]、["interpolate",interp,input,stop,out,...]、
 * ["step",input,defaultOut,stop,out,...]。
 */
class StyleExpression {
public:
    static QVariant evaluate(const QJsonValue& expr, const Feature& feature, double resolution,
                             double zoom = 0.0, QString* error = nullptr);
    static bool evaluateBool(const QJsonValue& expr, const Feature& feature, double resolution,
                             double zoom = 0.0, bool defaultResult = true);
    /** 解析过滤表达式；无效表达式返回空函数。 */
    static std::function<bool(const Feature&, double)> makeFilter(const QJsonValue& expr);
    /** 从 JSON 对象构建样式（颜色/宽度/半径/文字/图标等字段可为表达式）。 */
    static Style styleFromJson(const QJsonObject& obj, const Feature& feature, double resolution,
                               double zoom = 0.0, QString* error = nullptr);
    /** 从 JSON 构建样式函数（每要素按表达式求值）。 */
    static StyleFunction makeStyleFunction(const QJsonObject& obj);
    static bool isValid(const QJsonValue& expr, QString* error = nullptr);
};

} // namespace style
} // namespace maplite
