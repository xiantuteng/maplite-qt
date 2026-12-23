#include "maplite/style/StyleExpression.h"

#include "maplite/geom/Geometry.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <cmath>

namespace maplite {
namespace style {
namespace {

QString geometryTypeName(const Feature& f)
{
    if (!f.geometry()) {
        return QStringLiteral("Unknown");
    }
    switch (f.geometry()->type()) {
    case GeometryType::Point:
    case GeometryType::MultiPoint:
        return QStringLiteral("Point");
    case GeometryType::LineString:
    case GeometryType::MultiLineString:
        return QStringLiteral("LineString");
    case GeometryType::Polygon:
    case GeometryType::MultiPolygon:
        return QStringLiteral("Polygon");
    default:
        return QStringLiteral("Unknown");
    }
}

QVariant toNumberVariant(const QVariant& v, bool* ok = nullptr)
{
    if (v.type() == QVariant::Bool) {
        if (ok) *ok = true;
        return v.toBool() ? 1.0 : 0.0;
    }
    const QString s = v.toString();
    bool parsed = false;
    const double d = v.isValid() && (v.type() == QVariant::Double || v.type() == QVariant::Int
                                     || v.type() == QVariant::LongLong || v.type() == QVariant::UInt)
        ? v.toDouble(&parsed)
        : s.toDouble(&parsed);
    if (ok) *ok = parsed;
    return parsed ? QVariant(d) : QVariant(0.0);
}

QVariant colorVariant(const QVariant& v)
{
    if (v.type() == QVariant::Color) {
        return v;
    }
    const QColor c(v.toString());
    return c.isValid() ? QVariant(c) : QVariant(QColor(Qt::black));
}

double asDouble(const QVariant& v, double fallback = 0.0)
{
    if (v.type() == QVariant::Bool) return v.toBool() ? 1.0 : 0.0;
    bool ok = false;
    const double d = v.toDouble(&ok);
    if (ok) return d;
    const double parsed = v.toString().toDouble(&ok);
    return ok ? parsed : fallback;
}

bool asBool(const QVariant& v)
{
    if (v.type() == QVariant::Bool) return v.toBool();
    if (v.isNull() || !v.isValid()) return false;
    const QString s = v.toString();
    if (s == QStringLiteral("false") || s.isEmpty()) return false;
    if (s == QStringLiteral("true")) return true;
    return asDouble(v, 0.0) != 0.0;
}

QVariant evalImpl(const QJsonValue& expr, const Feature& feature, double resolution,
                  double zoom, QString* error)
{
    if (expr.isUndefined() || expr.isNull()) {
        return QVariant();
    }
    if (expr.isBool() || expr.isDouble() || expr.isString()) {
        return expr.toVariant();
    }
    if (expr.isObject()) {
        // literal object/array value
        return expr.toVariant();
    }
    if (!expr.isArray()) {
        return QVariant();
    }
    const QJsonArray arr = expr.toArray();
    if (arr.isEmpty()) {
        return QVariant();
    }
    const QString op = arr.at(0).toString();
    auto eval = [&](int index) {
        return index < arr.size() ? evalImpl(arr.at(index), feature, resolution, zoom, error)
                                  : QVariant();
    };
    auto ev = [&](const QJsonValue& v) { return evalImpl(v, feature, resolution, zoom, error); };
    if (op == QLatin1String("get")) {
        const QString key = eval(1).toString();
        return feature.properties().value(key);
    }
    if (op == QLatin1String("has")) {
        return feature.properties().contains(eval(1).toString());
    }
    if (op == QLatin1String("geometry-type")) {
        return geometryTypeName(feature);
    }
    if (op == QLatin1String("zoom")) {
        return zoom;
    }
    if (op == QLatin1String("resolution")) {
        return resolution;
    }
    if (op == QLatin1String("literal")) {
        return arr.size() > 1 ? arr.at(1).toVariant() : QVariant();
    }
    if (op == QLatin1String("!")) {
        return !asBool(eval(1));
    }
    if (op == QLatin1String("all") || op == QLatin1String("any")) {
        bool result = op == QLatin1String("all");
        for (int i = 1; i < arr.size(); ++i) {
            const bool b = asBool(ev(arr.at(i)));
            if (op == QLatin1String("all") && !b) return false;
            if (op == QLatin1String("any") && b) return true;
        }
        return result;
    }
    if (op == QLatin1String("==") || op == QLatin1String("!=")) {
        const QVariant a = eval(1);
        const QVariant b = eval(2);
        bool equal = false;
        const bool an = a.type() == QVariant::Double || a.type() == QVariant::Int
            || a.type() == QVariant::LongLong || a.type() == QVariant::UInt || a.type() == QVariant::Bool;
        const bool bn = b.type() == QVariant::Double || b.type() == QVariant::Int
            || b.type() == QVariant::LongLong || b.type() == QVariant::UInt || b.type() == QVariant::Bool;
        if (an || bn) {
            equal = std::abs(asDouble(a) - asDouble(b)) < 1e-12;
        } else {
            equal = a.toString() == b.toString();
        }
        return op == QLatin1String("==") ? equal : !equal;
    }
    if (op == QLatin1String("<") || op == QLatin1String("<=") || op == QLatin1String(">")
        || op == QLatin1String(">=")) {
        const double a = asDouble(eval(1));
        const double b = asDouble(eval(2));
        if (op == QLatin1String("<")) return a < b;
        if (op == QLatin1String("<=")) return a <= b;
        if (op == QLatin1String(">")) return a > b;
        return a >= b;
    }
    if (op == QLatin1String("+") || op == QLatin1String("-") || op == QLatin1String("*")
        || op == QLatin1String("/") || op == QLatin1String("%")) {
        const double a = asDouble(eval(1));
        const double b = asDouble(eval(2));
        if (op == QLatin1String("+")) return a + b;
        if (op == QLatin1String("-")) return a - b;
        if (op == QLatin1String("*")) return a * b;
        if (op == QLatin1String("/")) return b == 0.0 ? 0.0 : a / b;
        return b == 0.0 ? 0.0 : std::fmod(a, b);
    }
    if (op == QLatin1String("concat")) {
        QString out;
        for (int i = 1; i < arr.size(); ++i) out += eval(i).toString();
        return out;
    }
    if (op == QLatin1String("to-string")) return eval(1).toString();
    if (op == QLatin1String("to-number")) return toNumberVariant(eval(1));
    if (op == QLatin1String("to-color")) return colorVariant(eval(1));
    if (op == QLatin1String("coalesce")) {
        for (int i = 1; i < arr.size(); ++i) {
            const QVariant v = eval(i);
            if (v.isValid() && !v.isNull() && v.toString() != QStringLiteral("null")) {
                return v;
            }
        }
        return QVariant();
    }
    if (op == QLatin1String("case")) {
        int i = 1;
        while (i + 1 < arr.size()) {
            if (asBool(eval(i))) {
                return eval(i + 1);
            }
            i += 2;
        }
        return i < arr.size() ? eval(i) : QVariant();
    }
    if (op == QLatin1String("step")) {
        const double input = asDouble(eval(1));
        QVariant out = eval(2);
        for (int i = 3; i + 1 < arr.size(); i += 2) {
            if (input >= asDouble(eval(i))) {
                out = eval(i + 1);
            }
        }
        return out;
    }
    if (op == QLatin1String("interpolate")) {
        // ["interpolate", ["linear"], input, stop1, out1, stop2, out2, ...]
        if (arr.size() < 5) return QVariant();
        const double input = asDouble(eval(2));
        const double s0 = asDouble(eval(3));
        const QVariant o0 = eval(4);
        if (input <= s0) return o0;
        for (int i = 5; i + 1 < arr.size(); i += 2) {
            const double s1 = asDouble(eval(i));
            const QVariant o1 = eval(i + 1);
            if (input <= s1) {
                const double t = s1 > s0 ? (input - s0) / (s1 - s0) : 0.0;
                if (o0.type() == QVariant::Color || o1.type() == QVariant::Color) {
                    const QColor c0 = colorVariant(o0).value<QColor>();
                    const QColor c1 = colorVariant(o1).value<QColor>();
                    return QColor::fromRgbF(c0.redF() + (c1.redF() - c0.redF()) * t,
                                            c0.greenF() + (c1.greenF() - c0.greenF()) * t,
                                            c0.blueF() + (c1.blueF() - c0.blueF()) * t,
                                            c0.alphaF() + (c1.alphaF() - c0.alphaF()) * t);
                }
                return asDouble(o0) + (asDouble(o1) - asDouble(o0)) * t;
            }
        }
        return eval(arr.size() - 1);
    }
    if (error) {
        *error = QStringLiteral("unsupported expression operator: %1").arg(op);
    }
    return QVariant();
}

} // namespace

QVariant StyleExpression::evaluate(const QJsonValue& expr, const Feature& feature,
                                   double resolution, double zoom, QString* error)
{
    if (error) error->clear();
    return evalImpl(expr, feature, resolution, zoom, error);
}

bool StyleExpression::evaluateBool(const QJsonValue& expr, const Feature& feature,
                                   double resolution, double zoom, bool defaultResult)
{
    if (expr.isUndefined() || expr.isNull()) {
        return defaultResult;
    }
    QString error;
    const QVariant v = evaluate(expr, feature, resolution, zoom, &error);
    if (!error.isEmpty()) {
        return defaultResult;
    }
    return asBool(v);
}

std::function<bool(const Feature&, double)> StyleExpression::makeFilter(const QJsonValue& expr)
{
    QString error;
    if (!isValid(expr, &error) || expr.isUndefined() || expr.isNull()) {
        return {};
    }
    return [expr](const Feature& f, double res) {
        double zoom = 0.0;
        return StyleExpression::evaluateBool(expr, f, res, zoom, true);
    };
}

bool StyleExpression::isValid(const QJsonValue& expr, QString* error)
{
    Feature dummy;
    dummy.setGeometry(std::make_shared<geom::Point>(Coordinate(0, 0)));
    QString local;
    evaluate(expr, dummy, 1.0, 0.0, &local);
    if (error) *error = local;
    return local.isEmpty();
}

Style StyleExpression::styleFromJson(const QJsonObject& obj, const Feature& feature,
                                     double resolution, double zoom, QString* error)
{
    auto ev = [&](const QJsonValue& v) {
        if (v.isString() || v.isDouble() || v.isBool() || v.isArray() || v.isObject()) {
            // Strings starting with '#' / 'rgb' are colors unless expression array.
            return evaluate(v, feature, resolution, zoom, error);
        }
        return QVariant();
    };
    Style s;
    if (obj.contains(QStringLiteral("fill"))) {
        const QJsonObject fo = obj.value(QStringLiteral("fill")).toObject();
        Fill fill;
        if (fo.contains(QStringLiteral("color"))) fill.color = colorVariant(ev(fo.value(QStringLiteral("color")))).value<QColor>();
        s.fill = fill;
    }
    if (obj.contains(QStringLiteral("stroke"))) {
        const QJsonObject so = obj.value(QStringLiteral("stroke")).toObject();
        Stroke st;
        if (so.contains(QStringLiteral("color"))) st.color = colorVariant(ev(so.value(QStringLiteral("color")))).value<QColor>();
        if (so.contains(QStringLiteral("width"))) st.width = static_cast<float>(asDouble(ev(so.value(QStringLiteral("width"))), 1.5));
        if (so.contains(QStringLiteral("dash"))) {
            for (const QJsonValue& dv : so.value(QStringLiteral("dash")).toArray()) {
                st.lineDash.append(static_cast<float>(dv.toDouble()));
            }
        }
        if (so.contains(QStringLiteral("lineDash"))) {
            st.lineDash.clear();
            for (const QJsonValue& dv : so.value(QStringLiteral("lineDash")).toArray()) {
                st.lineDash.append(static_cast<float>(dv.toDouble()));
            }
        }
        s.stroke = st;
    }
    if (obj.contains(QStringLiteral("circle"))) {
        const QJsonObject co = obj.value(QStringLiteral("circle")).toObject();
        CircleStyle c;
        if (co.contains(QStringLiteral("radius"))) c.radius = static_cast<float>(asDouble(ev(co.value(QStringLiteral("radius"))), 6.0));
        if (co.contains(QStringLiteral("color"))) c.fill.color = colorVariant(ev(co.value(QStringLiteral("color")))).value<QColor>();
        if (co.contains(QStringLiteral("fill"))) {
            const QJsonObject fo = co.value(QStringLiteral("fill")).toObject();
            if (fo.contains(QStringLiteral("color"))) c.fill.color = colorVariant(ev(fo.value(QStringLiteral("color")))).value<QColor>();
        }
        if (co.contains(QStringLiteral("strokeColor"))) c.stroke.color = colorVariant(ev(co.value(QStringLiteral("strokeColor")))).value<QColor>();
        if (co.contains(QStringLiteral("strokeWidth"))) c.stroke.width = static_cast<float>(asDouble(ev(co.value(QStringLiteral("strokeWidth"))), 1.0));
        s.circle = c;
    }
    if (obj.contains(QStringLiteral("icon"))) {
        const QJsonObject io = obj.value(QStringLiteral("icon")).toObject();
        IconStyle ic;
        ic.src = io.value(QStringLiteral("src")).toString();
        if (io.contains(QStringLiteral("scale"))) ic.scale = static_cast<float>(asDouble(ev(io.value(QStringLiteral("scale"))), 1.0));
        if (io.contains(QStringLiteral("color"))) ic.color = colorVariant(ev(io.value(QStringLiteral("color")))).value<QColor>();
        if (io.contains(QStringLiteral("rotation"))) ic.rotation = asDouble(ev(io.value(QStringLiteral("rotation"))));
        s.icon = ic;
    }
    if (obj.contains(QStringLiteral("text"))) {
        const QJsonValue tv = obj.value(QStringLiteral("text"));
        TextStyle ts;
        if (tv.isObject()) {
            const QJsonObject to = tv.toObject();
            if (to.contains(QStringLiteral("text"))) ts.text = ev(to.value(QStringLiteral("text"))).toString();
            else if (to.contains(QStringLiteral("property"))) ts.text = feature.property(to.value(QStringLiteral("property")).toString()).toString();
            if (to.contains(QStringLiteral("fontSize"))) ts.fontSize = static_cast<float>(asDouble(ev(to.value(QStringLiteral("fontSize"))), 12.0));
            if (to.contains(QStringLiteral("color"))) ts.color = colorVariant(ev(to.value(QStringLiteral("color")))).value<QColor>();
            if (to.contains(QStringLiteral("offsetX"))) ts.offsetX = asDouble(ev(to.value(QStringLiteral("offsetX"))));
            if (to.contains(QStringLiteral("offsetY"))) ts.offsetY = asDouble(ev(to.value(QStringLiteral("offsetY"))));
        } else {
            ts.text = ev(tv).toString();
        }
        s.text = ts;
    }
    if (obj.contains(QStringLiteral("zIndex"))) {
        s.zIndex = static_cast<float>(asDouble(ev(obj.value(QStringLiteral("zIndex")))));
    }
    return s;
}

StyleFunction StyleExpression::makeStyleFunction(const QJsonObject& obj)
{
    return [obj](const Feature& feature, double resolution) {
        double zoom = resolution > 0.0 ? std::log2(156543.03392804097 / resolution) : 0.0;
        return styleFromJson(obj, feature, resolution, zoom, nullptr);
    };
}

} // namespace style
} // namespace maplite
