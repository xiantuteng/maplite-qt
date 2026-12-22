#include "maplite/style/MapboxStyle.h"
#include "maplite/qt/QtCompat.h"

#include "maplite/geom/Geometry.h"

#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace style {
namespace {

QString geometryTypeName(const Feature* feature)
{
    if (!feature || !feature->geometry()) {
        return QString();
    }
    switch (feature->geometry()->type()) {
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
        return QString();
    }
}

bool isNullVariant(const QVariant& v)
{
    return !v.isValid() || v.isNull();
}

bool toBool(const QVariant& v)
{
    if (isNullVariant(v)) {
        return false;
    }
    if (maplite::qt::variantTypeId(v) == QMetaType::Bool) {
        return v.toBool();
    }
    if (maplite::qt::variantTypeId(v) == QMetaType::QString) {
        return !v.toString().isEmpty();
    }
    if (v.canConvert<double>()) {
        const double d = v.toDouble();
        return d != 0.0 && !std::isnan(d);
    }
    return v.toBool();
}

bool toNumber(const QVariant& v, double* out)
{
    if (isNullVariant(v)) {
        return false;
    }
    if (maplite::qt::variantTypeId(v) == QMetaType::Bool) {
        *out = v.toBool() ? 1.0 : 0.0;
        return true;
    }
    bool ok = false;
    const double d = v.toDouble(&ok);
    if (ok && std::isfinite(d)) {
        *out = d;
        return true;
    }
    return false;
}

bool variantsEqual(const QVariant& a, const QVariant& b, bool exactNumeric = false)
{
    if (isNullVariant(a) && isNullVariant(b)) {
        return true;
    }
    if (isNullVariant(a) || isNullVariant(b)) {
        return false;
    }
    const bool aBool = (maplite::qt::variantTypeId(a) == QMetaType::Bool);
    const bool bBool = (maplite::qt::variantTypeId(b) == QMetaType::Bool);
    if (aBool || bBool) {
        return aBool && bBool && a.toBool() == b.toBool();
    }
    const bool aStr = (maplite::qt::variantTypeId(a) == QMetaType::QString);
    const bool bStr = (maplite::qt::variantTypeId(b) == QMetaType::QString);
    if (aStr || bStr) {
        return aStr && bStr && a.toString() == b.toString();
    }
    double na = 0.0;
    double nb = 0.0;
    if (toNumber(a, &na) && toNumber(b, &nb)) {
        return exactNumeric ? (na == nb) : (std::abs(na - nb) < 1e-9);
    }
    return a.toString() == b.toString();
}

Coordinate lineMidpoint(const QVector<Coordinate>& coords)
{
    if (coords.isEmpty()) {
        return Coordinate();
    }
    if (coords.size() == 1) {
        return coords.first();
    }
    double totalLen = 0.0;
    for (int i = 0; i + 1 < coords.size(); ++i) {
        totalLen += std::hypot(coords[i + 1].x - coords[i].x,
                               coords[i + 1].y - coords[i].y);
    }
    if (totalLen <= 1e-12) {
        return coords.first();
    }
    const double half = totalLen * 0.5;
    double acc = 0.0;
    for (int i = 0; i + 1 < coords.size(); ++i) {
        const double seg = std::hypot(coords[i + 1].x - coords[i].x,
                                      coords[i + 1].y - coords[i].y);
        if (acc + seg >= half && seg > 1e-12) {
            const double t = (half - acc) / seg;
            return Coordinate(coords[i].x + (coords[i + 1].x - coords[i].x) * t,
                              coords[i].y + (coords[i + 1].y - coords[i].y) * t);
        }
        acc += seg;
    }
    return coords.last();
}

int compareVariants(const QVariant& a, const QVariant& b, bool* ok)
{
    *ok = true;
    double na = 0.0;
    double nb = 0.0;
    if (maplite::qt::variantTypeId(a) != QMetaType::QString && maplite::qt::variantTypeId(b) != QMetaType::QString
        && toNumber(a, &na) && toNumber(b, &nb)) {
        if (na < nb) {
            return -1;
        }
        if (na > nb) {
            return 1;
        }
        return 0;
    }
    if (maplite::qt::variantTypeId(a) == QMetaType::QString && maplite::qt::variantTypeId(b) == QMetaType::QString) {
        const int cmp = QString::compare(a.toString(), b.toString());
        return cmp < 0 ? -1 : (cmp > 0 ? 1 : 0);
    }
    *ok = false;
    return 0;
}

double interpolationFactor(double input, double lower, double upper, double base)
{
    const double span = upper - lower;
    if (span <= 0.0) {
        return 0.0;
    }
    const double progress = input - lower;
    if (std::abs(base - 1.0) < 1e-6) {
        return std::clamp(progress / span, 0.0, 1.0);
    }
    const double denom = std::pow(base, span) - 1.0;
    if (std::abs(denom) < 1e-12) {
        return std::clamp(progress / span, 0.0, 1.0);
    }
    return std::clamp((std::pow(base, progress) - 1.0) / denom, 0.0, 1.0);
}

QVariant interpolateValues(const QVariant& a, const QVariant& b, double t)
{
    double na = 0.0;
    double nb = 0.0;
    if (maplite::qt::variantTypeId(a) == QMetaType::QColor || maplite::qt::variantTypeId(b) == QMetaType::QColor) {
        const QColor ca = maplite::qt::variantTypeId(a) == QMetaType::QColor
            ? a.value<QColor>()
            : MapboxStyle::parseColor(a.toString());
        const QColor cb = maplite::qt::variantTypeId(b) == QMetaType::QColor
            ? b.value<QColor>()
            : MapboxStyle::parseColor(b.toString());
        if (ca.isValid() && cb.isValid()) {
            const auto lerp = [t](qreal x, qreal y) { return x + (y - x) * t; };
            return QColor::fromRgbF(lerp(ca.redF(), cb.redF()),
                                    lerp(ca.greenF(), cb.greenF()),
                                    lerp(ca.blueF(), cb.blueF()),
                                    lerp(ca.alphaF(), cb.alphaF()));
        }
    }
    if (maplite::qt::variantTypeId(a) == QMetaType::QString || maplite::qt::variantTypeId(b) == QMetaType::QString) {
        const QColor ca = MapboxStyle::parseColor(a.toString());
        const QColor cb = MapboxStyle::parseColor(b.toString());
        if (ca.isValid() && cb.isValid()) {
            const auto lerp = [t](qreal x, qreal y) { return x + (y - x) * t; };
            return QColor::fromRgbF(lerp(ca.redF(), cb.redF()),
                                    lerp(ca.greenF(), cb.greenF()),
                                    lerp(ca.blueF(), cb.blueF()),
                                    lerp(ca.alphaF(), cb.alphaF()));
        }
    }
    if (toNumber(a, &na) && toNumber(b, &nb)) {
        return na + (nb - na) * t;
    }
    return t < 0.5 ? a : b;
}

QVariant evalJsonScalarOrArray(const QJsonValue& value, double zoom, const Feature* feature);

QVariant evalStopsObject(const QJsonObject& obj, double zoom, const Feature* feature)
{
    if (!obj.contains(QStringLiteral("stops"))) {
        return QVariant();
    }
    const QJsonArray stops = obj.value(QStringLiteral("stops")).toArray();
    const QVariant fallback = obj.contains(QStringLiteral("default"))
        ? obj.value(QStringLiteral("default")).toVariant()
        : QVariant();
    if (stops.isEmpty()) {
        return fallback;
    }
    const QString type = obj.value(QStringLiteral("type")).toString();
    const bool hasProperty = obj.contains(QStringLiteral("property")) && feature;
    const QVariant rawInput = hasProperty
        ? feature->property(obj.value(QStringLiteral("property")).toString())
        : QVariant(zoom);

    // 分类 stops（支持字符串、布尔和数值精确匹配）。
    if (type == QLatin1String("categorical")) {
        for (const QJsonValue& s : stops) {
            const QJsonArray pair = s.toArray();
            if (pair.size() < 2) {
                continue;
            }
            if (variantsEqual(rawInput, pair[0].toVariant(), true)) {
                return pair[1].toVariant();
            }
        }
        return fallback;
    }

    double input = zoom;
    if (hasProperty && !toNumber(rawInput, &input)) {
        return fallback;
    }
    const double base = obj.contains(QStringLiteral("base"))
        ? obj.value(QStringLiteral("base")).toDouble(1.0)
        : 1.0;
    const bool isInterval = (type == QLatin1String("interval"));

    struct Stop {
        double key = 0.0;
        QVariant val;
    };
    QVector<Stop> parsed;
    parsed.reserve(stops.size());
    for (const QJsonValue& s : stops) {
        const QJsonArray pair = s.toArray();
        if (pair.size() < 2) {
            continue;
        }
        double k = 0.0;
        if (toNumber(pair[0].toVariant(), &k)) {
            parsed.append({k, pair[1].toVariant()});
        }
    }
    if (parsed.isEmpty()) {
        return fallback;
    }
    if (input <= parsed.first().key) {
        return parsed.first().val;
    }
    if (input >= parsed.last().key) {
        return parsed.last().val;
    }
    for (int i = 0; i + 1 < parsed.size(); ++i) {
        const Stop& s0 = parsed[i];
        const Stop& s1 = parsed[i + 1];
        if (input >= s0.key && input <= s1.key) {
            if (isInterval) {
                return s0.val;
            }
            const double t = interpolationFactor(input, s0.key, s1.key, base);
            return interpolateValues(s0.val, s1.val, t);
        }
    }
    return parsed.last().val;
}

bool matchesLegacyFilter(const QString& op, const QJsonArray& arr, const Feature& feature)
{
    if (op == QLatin1String("has")) {
        return arr.size() >= 2 && feature.properties().contains(arr[1].toString())
            && !isNullVariant(feature.property(arr[1].toString()));
    }
    if (op == QLatin1String("!has")) {
        return arr.size() >= 2
            && (!feature.properties().contains(arr[1].toString())
                || isNullVariant(feature.property(arr[1].toString())));
    }
    if (arr.size() < 3) {
        return false;
    }
    const QString key = arr[1].toString();
    const QVariant lhs = (key == QLatin1String("$type"))
        ? QVariant(geometryTypeName(&feature))
        : feature.property(key);

    if (op == QLatin1String("in")) {
        for (int i = 2; i < arr.size(); ++i) {
            if (variantsEqual(lhs, arr[i].toVariant())) {
                return true;
            }
        }
        return false;
    }
    if (op == QLatin1String("!in")) {
        for (int i = 2; i < arr.size(); ++i) {
            if (variantsEqual(lhs, arr[i].toVariant())) {
                return false;
            }
        }
        return true;
    }
    const QVariant rhs = arr[2].toVariant();
    if (op == QLatin1String("==")) {
        return variantsEqual(lhs, rhs);
    }
    if (op == QLatin1String("!=")) {
        return !variantsEqual(lhs, rhs);
    }
    bool ok = false;
    const int cmp = compareVariants(lhs, rhs, &ok);
    if (!ok) {
        return false;
    }
    if (op == QLatin1String("<")) {
        return cmp < 0;
    }
    if (op == QLatin1String("<=")) {
        return cmp <= 0;
    }
    if (op == QLatin1String(">")) {
        return cmp > 0;
    }
    if (op == QLatin1String(">=")) {
        return cmp >= 0;
    }
    return false;
}

QVariant evalExpressionArray(const QJsonArray& arr, double zoom, const Feature* feature)
{
    if (arr.isEmpty()) {
        return QVariant();
    }
    if (!arr[0].isString()) {
        return arr.toVariantList();
    }
    const QString op = arr[0].toString();

    if (op == QLatin1String("zoom")) {
        return zoom;
    }
    if (op == QLatin1String("geometry-type")) {
        return geometryTypeName(feature);
    }
    if (op == QLatin1String("literal")) {
        return arr.size() >= 2 ? arr[1].toVariant() : QVariant();
    }
    if (op == QLatin1String("get")) {
        if (arr.size() < 2 || !feature) {
            return QVariant();
        }
        const QString key = evalJsonScalarOrArray(arr[1], zoom, feature).toString();
        return feature->property(key);
    }
    if (op == QLatin1String("has")) {
        if (arr.size() < 2 || !feature) {
            return false;
        }
        const QString key = evalJsonScalarOrArray(arr[1], zoom, feature).toString();
        return feature->properties().contains(key) && !isNullVariant(feature->property(key));
    }
    if (op == QLatin1String("coalesce")) {
        for (int i = 1; i < arr.size(); ++i) {
            const QVariant v = evalJsonScalarOrArray(arr[i], zoom, feature);
            // MapLibre 规范中 coalesce 仅跳过 null/undefined，空字符串属于有效结果。
            if (!isNullVariant(v)) {
                return v;
            }
        }
        return QVariant();
    }
    if (op == QLatin1String("to-number")) {
        for (int i = 1; i < arr.size(); ++i) {
            double d = 0.0;
            if (toNumber(evalJsonScalarOrArray(arr[i], zoom, feature), &d)) {
                return d;
            }
        }
        return 0.0;
    }
    if (op == QLatin1String("to-string")) {
        return arr.size() >= 2 ? evalJsonScalarOrArray(arr[1], zoom, feature).toString() : QString();
    }
    if (op == QLatin1String("+")) {
        double sum = 0.0;
        for (int i = 1; i < arr.size(); ++i) {
            double d = 0.0;
            if (toNumber(evalJsonScalarOrArray(arr[i], zoom, feature), &d)) {
                sum += d;
            }
        }
        return sum;
    }
    if (op == QLatin1String("-")) {
        if (arr.size() == 2) {
            double d = 0.0;
            toNumber(evalJsonScalarOrArray(arr[1], zoom, feature), &d);
            return -d;
        }
        if (arr.size() >= 3) {
            double a = 0.0, b = 0.0;
            toNumber(evalJsonScalarOrArray(arr[1], zoom, feature), &a);
            toNumber(evalJsonScalarOrArray(arr[2], zoom, feature), &b);
            return a - b;
        }
        return 0.0;
    }
    if (op == QLatin1String("*")) {
        double prod = 1.0;
        for (int i = 1; i < arr.size(); ++i) {
            double d = 0.0;
            if (toNumber(evalJsonScalarOrArray(arr[i], zoom, feature), &d)) {
                prod *= d;
            }
        }
        return prod;
    }
    if (op == QLatin1String("/")) {
        if (arr.size() >= 3) {
            double a = 0.0, b = 1.0;
            toNumber(evalJsonScalarOrArray(arr[1], zoom, feature), &a);
            toNumber(evalJsonScalarOrArray(arr[2], zoom, feature), &b);
            return std::abs(b) > 1e-12 ? a / b : 0.0;
        }
        return 0.0;
    }
    if (op == QLatin1String("!")) {
        return arr.size() >= 2 ? !toBool(evalJsonScalarOrArray(arr[1], zoom, feature)) : true;
    }
    if (op == QLatin1String("all")) {
        for (int i = 1; i < arr.size(); ++i) {
            if (!toBool(evalJsonScalarOrArray(arr[i], zoom, feature))) {
                return false;
            }
        }
        return true;
    }
    if (op == QLatin1String("any")) {
        for (int i = 1; i < arr.size(); ++i) {
            if (toBool(evalJsonScalarOrArray(arr[i], zoom, feature))) {
                return true;
            }
        }
        return false;
    }
    if (op == QLatin1String("==") || op == QLatin1String("!=")
        || op == QLatin1String("<") || op == QLatin1String("<=")
        || op == QLatin1String(">") || op == QLatin1String(">=")) {
        if (arr.size() < 3) {
            return false;
        }
        const QVariant a = evalJsonScalarOrArray(arr[1], zoom, feature);
        const QVariant b = evalJsonScalarOrArray(arr[2], zoom, feature);
        if (op == QLatin1String("==")) {
            return variantsEqual(a, b);
        }
        if (op == QLatin1String("!=")) {
            return !variantsEqual(a, b);
        }
        bool ok = false;
        const int cmp = compareVariants(a, b, &ok);
        if (!ok) {
            return false;
        }
        if (op == QLatin1String("<")) {
            return cmp < 0;
        }
        if (op == QLatin1String("<=")) {
            return cmp <= 0;
        }
        if (op == QLatin1String(">")) {
            return cmp > 0;
        }
        return cmp >= 0;
    }
    if (op == QLatin1String("in")) {
        if (arr.size() < 3) {
            return false;
        }
        const QVariant needle = evalJsonScalarOrArray(arr[1], zoom, feature);
        if (arr[2].isString()) {
            return arr[2].toString().contains(needle.toString());
        }
        if (arr[2].isArray()) {
            for (const QJsonValue& item : arr[2].toArray()) {
                if (variantsEqual(needle, item.toVariant())) {
                    return true;
                }
            }
            return false;
        }
        return false;
    }
    if (op == QLatin1String("case")) {
        for (int i = 1; i + 1 < arr.size(); i += 2) {
            if (toBool(evalJsonScalarOrArray(arr[i], zoom, feature))) {
                return evalJsonScalarOrArray(arr[i + 1], zoom, feature);
            }
        }
        if (arr.size() % 2 == 0) {
            return evalJsonScalarOrArray(arr.last(), zoom, feature);
        }
        return QVariant();
    }
    if (op == QLatin1String("match")) {
        if (arr.size() < 4) {
            return QVariant();
        }
        const QVariant input = evalJsonScalarOrArray(arr[1], zoom, feature);
        int i = 2;
        while (i + 1 < arr.size()) {
            bool matched = false;
            const QJsonValue label = arr[i];
            if (label.isArray()) {
                for (const QJsonValue& candidate : label.toArray()) {
                    if (variantsEqual(input, candidate.toVariant())) {
                        matched = true;
                        break;
                    }
                }
            } else {
                matched = variantsEqual(input, label.toVariant());
            }
            if (matched) {
                return evalJsonScalarOrArray(arr[i + 1], zoom, feature);
            }
            i += 2;
        }
        // Fallback output is the final odd element.
        if (i < arr.size()) {
            return evalJsonScalarOrArray(arr[i], zoom, feature);
        }
        return QVariant();
    }
    if (op == QLatin1String("step")) {
        if (arr.size() < 4) {
            return QVariant();
        }
        double input = 0.0;
        if (!toNumber(evalJsonScalarOrArray(arr[1], zoom, feature), &input)) {
            return evalJsonScalarOrArray(arr[2], zoom, feature);
        }
        QJsonValue chosen = arr[2];
        for (int i = 3; i + 1 < arr.size(); i += 2) {
            const double stop = arr[i].toDouble();
            if (input >= stop) {
                chosen = arr[i + 1];
            } else {
                break;
            }
        }
        return evalJsonScalarOrArray(chosen, zoom, feature);
    }
    if (op == QLatin1String("interpolate") || op == QLatin1String("interpolate-hcl")
        || op == QLatin1String("interpolate-lab")) {
        if (arr.size() < 5) {
            return QVariant();
        }
        double base = 1.0;
        const QJsonArray interpSpec = arr[1].toArray();
        if (!interpSpec.isEmpty() && interpSpec[0].toString() == QLatin1String("exponential")
            && interpSpec.size() >= 2) {
            base = interpSpec[1].toDouble(1.0);
        }
        double input = 0.0;
        if (!toNumber(evalJsonScalarOrArray(arr[2], zoom, feature), &input)) {
            return QVariant();
        }
        const int firstStopIdx = 3;
        const int numPairs = (arr.size() - firstStopIdx) / 2;
        if (numPairs <= 0) {
            return QVariant();
        }
        const double firstKey = arr[firstStopIdx].toDouble();
        if (input <= firstKey) {
            return evalJsonScalarOrArray(arr[firstStopIdx + 1], zoom, feature);
        }
        const int lastIdx = firstStopIdx + (numPairs - 1) * 2;
        const double lastKey = arr[lastIdx].toDouble();
        if (input >= lastKey) {
            return evalJsonScalarOrArray(arr[lastIdx + 1], zoom, feature);
        }
        for (int i = 0; i + 1 < numPairs; ++i) {
            const int idx0 = firstStopIdx + i * 2;
            const int idx1 = idx0 + 2;
            const double k0 = arr[idx0].toDouble();
            const double k1 = arr[idx1].toDouble();
            if (input >= k0 && input <= k1) {
                const QVariant v0 = evalJsonScalarOrArray(arr[idx0 + 1], zoom, feature);
                const QVariant v1 = evalJsonScalarOrArray(arr[idx1 + 1], zoom, feature);
                const double t = interpolationFactor(input, k0, k1, base);
                return interpolateValues(v0, v1, t);
            }
        }
        return evalJsonScalarOrArray(arr[lastIdx + 1], zoom, feature);
    }

    // Unknown operator: treat as literal list (e.g. font stacks, dasharrays).
    return arr.toVariantList();
}

QVariant evalJsonScalarOrArray(const QJsonValue& value, double zoom, const Feature* feature)
{
    if (value.isNull() || value.isUndefined()) {
        return QVariant();
    }
    if (value.isArray()) {
        return evalExpressionArray(value.toArray(), zoom, feature);
    }
    if (value.isObject()) {
        return evalStopsObject(value.toObject(), zoom, feature);
    }
    return value.toVariant();
}

QString resolveTextField(const QJsonValue& expr, double zoom, const Feature& feature,
                         const QString& preferredLang)
{
    if (expr.isUndefined() || expr.isNull()) {
        return QString();
    }
    if (expr.isString()) {
        QString tmpl = expr.toString();
        if (!tmpl.contains(QLatin1Char('{'))) {
            return tmpl;
        }
        // Replace `{key}` tokens; if asking for generic `{name}`, prefer localized name if present.
        static const QRegularExpression tokenRe(QStringLiteral("\\{([^}]+)\\}"));
        QString out;
        int lastPos = 0;
        auto it = tokenRe.globalMatch(tmpl);
        while (it.hasNext()) {
            const auto match = it.next();
            out.append(tmpl.mid(lastPos, match.capturedStart() - lastPos));
            const QString key = match.captured(1);
            QString val;
            if ((key == QLatin1String("name") || key == QLatin1String("name_en"))
                && !preferredLang.isEmpty()) {
                val = feature.property(QStringLiteral("name:") + preferredLang).toString();
            }
            if (val.isEmpty()) {
                val = feature.property(key).toString();
            }
            if (val.isEmpty() && key.startsWith(QLatin1String("name:"))) {
                val = feature.property(QStringLiteral("name")).toString();
            }
            out.append(val);
            lastPos = match.capturedEnd();
        }
        out.append(tmpl.mid(lastPos));
        return out.trimmed();
    }
    const QVariant evaluated = MapboxStyle::evaluateExpression(expr, zoom, &feature);
    return evaluated.toString().trimmed();
}

int fontWeightFromLayout(const QJsonObject& layout, double zoom, const Feature& feature)
{
    if (!layout.contains(QStringLiteral("text-font"))) {
        return QFont::Medium;
    }
    const QVariant v = MapboxStyle::evaluateExpression(layout.value(QStringLiteral("text-font")),
                                                       zoom, &feature);
    QString joined;
    if (maplite::qt::variantTypeId(v) == QMetaType::QVariantList) {
        for (const QVariant& item : v.toList()) {
            joined += item.toString().toLower() + QLatin1Char(' ');
        }
    } else {
        joined = v.toString().toLower();
    }
    if (joined.contains(QLatin1String("bold"))) {
        return joined.contains(QLatin1String("semi")) ? QFont::DemiBold : QFont::Bold;
    }
    if (joined.contains(QLatin1String("medium"))) {
        return QFont::Medium;
    }
    if (joined.contains(QLatin1String("light"))) {
        return QFont::Light;
    }
    return QFont::Normal;
}

const format::MvtLayer* findLayer(const format::MvtTile& tile, const QString& sourceLayer)
{
    for (const format::MvtLayer& layer : tile.layers) {
        if (layer.name == sourceLayer) {
            return &layer;
        }
    }
    return nullptr;
}

Qt::PenCapStyle parseLineCap(const QString& cap)
{
    if (cap == QLatin1String("round")) {
        return Qt::RoundCap;
    }
    if (cap == QLatin1String("square")) {
        return Qt::SquareCap;
    }
    return Qt::FlatCap;
}

Qt::PenJoinStyle parseLineJoin(const QString& join)
{
    if (join == QLatin1String("round")) {
        return Qt::RoundJoin;
    }
    if (join == QLatin1String("bevel")) {
        return Qt::BevelJoin;
    }
    return Qt::MiterJoin;
}

QColor applyOpacity(QColor color, double opacity)
{
    if (!color.isValid()) {
        return color;
    }
    const double a = std::clamp(color.alphaF() * opacity, 0.0, 1.0);
    color.setAlphaF(static_cast<float>(a));
    return color;
}

void drawPolygonGeometry(QPainter& p, const geom::Polygon* poly, double scale)
{
    const auto& rings = poly->rings();
    if (rings.isEmpty()) {
        return;
    }
    if (rings.size() == 1) {
        const auto& ring = rings.first();
        if (ring.isEmpty()) {
            return;
        }
        QPolygonF qpoly;
        qpoly.reserve(ring.size());
        for (const Coordinate& c : ring) {
            qpoly.append(QPointF(c.x * scale, c.y * scale));
        }
        p.drawPolygon(qpoly, Qt::OddEvenFill);
    } else {
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        for (const auto& ring : rings) {
            if (ring.isEmpty()) {
                continue;
            }
            QPolygonF qpoly;
            qpoly.reserve(ring.size());
            for (const Coordinate& c : ring) {
                qpoly.append(QPointF(c.x * scale, c.y * scale));
            }
            path.addPolygon(qpoly);
        }
        p.drawPath(path);
    }
}

void drawLineGeometry(QPainter& p, const geom::LineString* ls, double scale)
{
    const auto& coords = ls->coordinates();
    if (coords.size() < 2) {
        return;
    }
    QPolygonF qline;
    qline.reserve(coords.size());
    for (const Coordinate& c : coords) {
        qline.append(QPointF(c.x * scale, c.y * scale));
    }
    p.drawPolyline(qline);
}

QColor evalColor(const QJsonObject& obj, const char* key, double zoom, const Feature* feat,
                 const QColor& fallback)
{
    const QLatin1String k(key);
    if (!obj.contains(k)) {
        return fallback;
    }
    const QVariant v = MapboxStyle::evaluateExpression(obj.value(k), zoom, feat);
    if (maplite::qt::variantTypeId(v) == QMetaType::QColor) {
        const QColor c = v.value<QColor>();
        return c.isValid() ? c : fallback;
    }
    const QColor c = MapboxStyle::parseColor(v.toString());
    return c.isValid() ? c : fallback;
}

double evalNumber(const QJsonObject& obj, const char* key, double zoom, const Feature* feat,
                  double fallback)
{
    const QLatin1String k(key);
    if (!obj.contains(k)) {
        return fallback;
    }
    double d = fallback;
    if (toNumber(MapboxStyle::evaluateExpression(obj.value(k), zoom, feat), &d)) {
        return d;
    }
    return fallback;
}

} // namespace

QColor MapboxStyle::parseColor(const QString& rawText)
{
    const QString text = rawText.trimmed().toLower();
    if (text.isEmpty()) {
        return QColor();
    }
    if (text.startsWith(QLatin1String("hsl"))) {
        static const QRegularExpression hslRe(
            QStringLiteral("^hsla?\\(\\s*([0-9.+-]+)\\s*,\\s*([0-9.]+)%?\\s*,\\s*([0-9.]+)%?(?:\\s*,\\s*([0-9.]+))?\\s*\\)$"));
        const auto m = hslRe.match(text);
        if (m.hasMatch()) {
            double h = m.captured(1).toDouble();
            h = std::fmod(h, 360.0);
            if (h < 0.0) {
                h += 360.0;
            }
            const double s = std::clamp(m.captured(2).toDouble() / 100.0, 0.0, 1.0);
            const double l = std::clamp(m.captured(3).toDouble() / 100.0, 0.0, 1.0);
            const double a = m.captured(4).isEmpty()
                ? 1.0
                : std::clamp(m.captured(4).toDouble(), 0.0, 1.0);
            return QColor::fromHslF(static_cast<float>(h / 360.0),
                                    static_cast<float>(s),
                                    static_cast<float>(l),
                                    static_cast<float>(a));
        }
    }
    if (text.startsWith(QLatin1String("rgb"))) {
        static const QRegularExpression rgbRe(
            QStringLiteral("^rgba?\\(\\s*([0-9.]+)\\s*,\\s*([0-9.]+)\\s*,\\s*([0-9.]+)(?:\\s*,\\s*([0-9.]+))?\\s*\\)$"));
        const auto m = rgbRe.match(text);
        if (m.hasMatch()) {
            const int r = std::clamp(static_cast<int>(std::lround(m.captured(1).toDouble())), 0, 255);
            const int g = std::clamp(static_cast<int>(std::lround(m.captured(2).toDouble())), 0, 255);
            const int b = std::clamp(static_cast<int>(std::lround(m.captured(3).toDouble())), 0, 255);
            const double a = m.captured(4).isEmpty()
                ? 1.0
                : std::clamp(m.captured(4).toDouble(), 0.0, 1.0);
            return QColor(r, g, b, static_cast<int>(std::lround(a * 255.0)));
        }
    }
    if (text.startsWith(QLatin1Char('#')) && text.size() == 9) {
        // CSS #rrggbbaa -> Qt uses #aarrggbb.
        const QString rr = text.mid(1, 2);
        const QString gg = text.mid(3, 2);
        const QString bb = text.mid(5, 2);
        const QString aa = text.mid(7, 2);
        const QColor c(QLatin1Char('#') + aa + rr + gg + bb);
        if (c.isValid()) {
            return c;
        }
    }
    const QColor c(text);
    return c.isValid() ? c : QColor();
}

QColor MapboxStyle::parseColor(const QJsonValue& value, const QColor& fallback)
{
    if (!value.isString()) {
        return fallback;
    }
    const QColor c = parseColor(value.toString());
    return c.isValid() ? c : fallback;
}

std::shared_ptr<const MapboxStyle> MapboxStyle::fromJson(const QByteArray& json, QString* error)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) {
            *error = parseError.error != QJsonParseError::NoError
                ? parseError.errorString()
                : QStringLiteral("Style JSON root is not an object");
        }
        return nullptr;
    }
    const QJsonObject root = doc.object();
    const QJsonValue versionVal = root.value(QStringLiteral("version"));
    if (!versionVal.isDouble() || versionVal.toDouble() != 8.0) {
        if (error) {
            *error = QStringLiteral("Style JSON must specify version: 8");
        }
        return nullptr;
    }
    const QJsonArray layersArr = root.value(QStringLiteral("layers")).toArray();
    if (layersArr.isEmpty()) {
        if (error) {
            *error = QStringLiteral("Style JSON contains no layers");
        }
        return nullptr;
    }
    static const QSet<QString> kKnownTypes = {
        QStringLiteral("background"), QStringLiteral("fill"), QStringLiteral("line"),
        QStringLiteral("symbol"), QStringLiteral("circle"), QStringLiteral("raster"),
        QStringLiteral("hillshade"), QStringLiteral("fill-extrusion"), QStringLiteral("heatmap")
    };
    auto style = std::make_shared<MapboxStyle>();
    style->name_ = root.value(QStringLiteral("name")).toString();
    style->layers_.reserve(layersArr.size());
    for (const QJsonValue& lv : layersArr) {
        if (!lv.isObject()) {
            continue;
        }
        const QJsonObject lo = lv.toObject();
        const QString id = lo.value(QStringLiteral("id")).toString();
        const QString type = lo.value(QStringLiteral("type")).toString();
        if (id.isEmpty() || !kKnownTypes.contains(type)) {
            continue;
        }
        Layer layer;
        layer.id = id;
        layer.type = type;
        layer.source = lo.value(QStringLiteral("source")).toString();
        layer.sourceLayer = lo.value(QStringLiteral("source-layer")).toString();
        if (lo.contains(QStringLiteral("minzoom"))) {
            layer.minzoom = lo.value(QStringLiteral("minzoom")).toDouble(0.0);
        }
        if (lo.contains(QStringLiteral("maxzoom"))) {
            layer.maxzoom = lo.value(QStringLiteral("maxzoom")).toDouble(24.0);
        }
        layer.filter = lo.value(QStringLiteral("filter"));
        layer.paint = lo.value(QStringLiteral("paint")).toObject();
        layer.layout = lo.value(QStringLiteral("layout")).toObject();
        if (layer.layout.value(QStringLiteral("visibility")).toString() == QLatin1String("none")) {
            layer.visible = false;
        }
        style->layers_.append(std::move(layer));
    }
    if (style->layers_.isEmpty()) {
        if (error) {
            *error = QStringLiteral("Style JSON contains no valid layers");
        }
        return nullptr;
    }
    return style;
}

std::shared_ptr<const MapboxStyle> MapboxStyle::fromFile(const QString& path, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return nullptr;
    }
    return fromJson(file.readAll(), error);
}

QVariant MapboxStyle::evaluateExpression(const QJsonValue& expr, double zoom,
                                         const Feature* feature)
{
    return evalJsonScalarOrArray(expr, zoom, feature);
}

bool MapboxStyle::matchesFilter(const QJsonValue& filter, double zoom, const Feature& feature)
{
    if (filter.isUndefined() || filter.isNull()) {
        return true;
    }
    if (!filter.isArray()) {
        return toBool(filter.toVariant());
    }
    const QJsonArray arr = filter.toArray();
    if (arr.isEmpty()) {
        return true;
    }
    const QString op = arr[0].toString();
    // 区分旧版过滤语法与 GL v8 表达式：若任一操作数是嵌套表达式数组（如 ["==", "road", ["get", "class"]]），则按 GL v8 求值。
    if (op == QLatin1String("has") || op == QLatin1String("!has")) {
        if (arr.size() == 2 && arr[1].isString()) {
            return matchesLegacyFilter(op, arr, feature);
        }
    }
    if ((op == QLatin1String("==") || op == QLatin1String("!=")
         || op == QLatin1String("<") || op == QLatin1String("<=")
         || op == QLatin1String(">") || op == QLatin1String(">=")
         || op == QLatin1String("in") || op == QLatin1String("!in"))
        && arr.size() >= 3 && arr[1].isString()) {
        bool hasExprArg = false;
        for (int i = 2; i < arr.size(); ++i) {
            if (arr[i].isArray() || arr[i].isObject()) {
                hasExprArg = true;
                break;
            }
        }
        if (!hasExprArg) {
            return matchesLegacyFilter(op, arr, feature);
        }
    }
    if (op == QLatin1String("all")) {
        for (int i = 1; i < arr.size(); ++i) {
            if (!matchesFilter(arr[i], zoom, feature)) {
                return false;
            }
        }
        return true;
    }
    if (op == QLatin1String("any")) {
        for (int i = 1; i < arr.size(); ++i) {
            if (matchesFilter(arr[i], zoom, feature)) {
                return true;
            }
        }
        return false;
    }
    if (op == QLatin1String("none")) {
        for (int i = 1; i < arr.size(); ++i) {
            if (matchesFilter(arr[i], zoom, feature)) {
                return false;
            }
        }
        return true;
    }
    return toBool(evalExpressionArray(arr, zoom, &feature));
}

QImage MapboxStyle::renderTile(const format::MvtTile& tile, int zoom, int tileSize,
                               double labelScale, bool drawLabels) const
{
    tileSize = std::max(64, tileSize);
    const double pixelScale = static_cast<double>(tileSize) / 256.0;
    const double z = static_cast<double>(zoom);

    QImage img(tileSize, tileSize, QImage::Format_RGBA8888);
    img.fill(QColor(240, 240, 233));

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    for (const Layer& layer : layers_) {
        if (!layer.visible || z < layer.minzoom || z >= layer.maxzoom) {
            continue;
        }
        if (layer.type == QLatin1String("background")) {
            const QColor bg = evalColor(layer.paint, "background-color", z, nullptr,
                                        QColor(240, 240, 233));
            const double opacity = evalNumber(layer.paint, "background-opacity", z, nullptr, 1.0);
            if (opacity > 0.0 && bg.isValid()) {
                // 使用 QPainter::fillRect 按图层顺序执行透明度合成，避免直接覆盖先前图层。
                p.fillRect(img.rect(), applyOpacity(bg, opacity));
            }
            continue;
        }
        if (layer.type == QLatin1String("symbol")) {
            // Labels are rendered either in screen space or in a single pass below when drawLabels=true.
            continue;
        }
        if (layer.sourceLayer.isEmpty()) {
            continue;
        }
        const format::MvtLayer* mvtLayer = findLayer(tile, layer.sourceLayer);
        if (!mvtLayer || mvtLayer->features.isEmpty()) {
            continue;
        }
        const double scale = static_cast<double>(tileSize) / std::max<quint32>(1, mvtLayer->extent);

        if (layer.type == QLatin1String("fill")) {
            const bool fillAa = !layer.paint.contains(QStringLiteral("fill-antialias"))
                || layer.paint.value(QStringLiteral("fill-antialias")).toBool(true);
            p.setRenderHint(QPainter::Antialiasing, fillAa);
            for (const auto& feat : mvtLayer->features) {
                if (!feat || !feat->geometry() || !matchesFilter(layer.filter, z, *feat)) {
                    continue;
                }
                const GeometryType gtype = feat->geometry()->type();
                if (gtype != GeometryType::Polygon && gtype != GeometryType::MultiPolygon) {
                    continue;
                }
                const double opacity = evalNumber(layer.paint, "fill-opacity", z, feat.get(), 1.0);
                if (opacity <= 0.001) {
                    continue;
                }
                const QColor fillColor = applyOpacity(
                    evalColor(layer.paint, "fill-color", z, feat.get(), QColor(200, 200, 200)),
                    opacity);
                p.setBrush(fillColor);
                if (layer.paint.contains(QStringLiteral("fill-outline-color"))) {
                    const QColor outline = applyOpacity(
                        evalColor(layer.paint, "fill-outline-color", z, feat.get(), Qt::transparent),
                        opacity);
                    p.setPen(outline.alpha() > 0 ? QPen(outline, 0.5 * pixelScale) : QPen(Qt::NoPen));
                } else {
                    p.setPen(Qt::NoPen);
                }
                if (gtype == GeometryType::Polygon) {
                    drawPolygonGeometry(p, static_cast<const geom::Polygon*>(feat->geometry().get()), scale);
                } else {
                    const auto* mp = static_cast<const geom::MultiPolygon*>(feat->geometry().get());
                    for (const auto& rings : mp->polygons()) {
                        const geom::Polygon poly(rings);
                        drawPolygonGeometry(p, &poly, scale);
                    }
                }
            }
            p.setRenderHint(QPainter::Antialiasing, true);
        } else if (layer.type == QLatin1String("line")) {
            const Qt::PenCapStyle cap = parseLineCap(
                layer.layout.value(QStringLiteral("line-cap")).toString(QStringLiteral("butt")));
            const Qt::PenJoinStyle join = parseLineJoin(
                layer.layout.value(QStringLiteral("line-join")).toString(QStringLiteral("miter")));
            const bool hasDashArray = layer.paint.contains(QStringLiteral("line-dasharray"));
            const QJsonValue dashExpr = hasDashArray
                ? layer.paint.value(QStringLiteral("line-dasharray"))
                : QJsonValue();
            p.setBrush(Qt::NoBrush);
            for (const auto& feat : mvtLayer->features) {
                if (!feat || !feat->geometry() || !matchesFilter(layer.filter, z, *feat)) {
                    continue;
                }
                const GeometryType gtype = feat->geometry()->type();
                if (gtype != GeometryType::LineString && gtype != GeometryType::MultiLineString
                    && gtype != GeometryType::Polygon && gtype != GeometryType::MultiPolygon) {
                    continue;
                }
                const double width = evalNumber(layer.paint, "line-width", z, feat.get(), 1.0);
                if (width <= 0.01) {
                    continue;
                }
                const double opacity = evalNumber(layer.paint, "line-opacity", z, feat.get(), 1.0);
                if (opacity <= 0.001) {
                    continue;
                }
                const QColor lineColor = applyOpacity(
                    evalColor(layer.paint, "line-color", z, feat.get(), QColor(128, 128, 128)),
                    opacity);
                if (lineColor.alpha() <= 0) {
                    continue;
                }
                QPen pen(lineColor, width * pixelScale, Qt::SolidLine, cap, join);
                if (hasDashArray) {
                    QVector<qreal> dashPattern;
                    const QVariant dv = evaluateExpression(dashExpr, z, feat.get());
                    if (maplite::qt::variantTypeId(dv) == QMetaType::QVariantList) {
                        for (const QVariant& item : dv.toList()) {
                            double len = 0.0;
                            if (toNumber(item, &len) && len > 0.0) {
                                dashPattern.append(len);
                            }
                        }
                    }
                    if (!dashPattern.isEmpty()) {
                        pen.setDashPattern(dashPattern);
                    }
                }
                p.setPen(pen);
                if (gtype == GeometryType::LineString) {
                    drawLineGeometry(p, static_cast<const geom::LineString*>(feat->geometry().get()), scale);
                } else if (gtype == GeometryType::MultiLineString) {
                    const auto* ml = static_cast<const geom::MultiLineString*>(feat->geometry().get());
                    for (const auto& coords : ml->lines()) {
                        const geom::LineString ls(coords);
                        drawLineGeometry(p, &ls, scale);
                    }
                } else if (gtype == GeometryType::Polygon) {
                    const auto* poly = static_cast<const geom::Polygon*>(feat->geometry().get());
                    for (const auto& ring : poly->rings()) {
                        if (ring.size() < 2) {
                            continue;
                        }
                        QPolygonF qring;
                        qring.reserve(ring.size());
                        for (const Coordinate& c : ring) {
                            qring.append(QPointF(c.x * scale, c.y * scale));
                        }
                        p.drawPolyline(qring);
                    }
                } else {
                    const auto* mp = static_cast<const geom::MultiPolygon*>(feat->geometry().get());
                    for (const auto& rings : mp->polygons()) {
                        for (const auto& ring : rings) {
                            if (ring.size() < 2) {
                                continue;
                            }
                            QPolygonF qring;
                            qring.reserve(ring.size());
                            for (const Coordinate& c : ring) {
                                qring.append(QPointF(c.x * scale, c.y * scale));
                            }
                            p.drawPolyline(qring);
                        }
                    }
                }
            }
        } else if (layer.type == QLatin1String("circle")) {
            for (const auto& feat : mvtLayer->features) {
                if (!feat || !feat->geometry() || !matchesFilter(layer.filter, z, *feat)) {
                    continue;
                }
                if (feat->geometry()->type() != GeometryType::Point) {
                    continue;
                }
                const double radius = evalNumber(layer.paint, "circle-radius", z, feat.get(), 3.0);
                const double opacity = evalNumber(layer.paint, "circle-opacity", z, feat.get(), 1.0);
                if (radius <= 0.0 || opacity <= 0.001) {
                    continue;
                }
                const QColor color = applyOpacity(
                    evalColor(layer.paint, "circle-color", z, feat.get(), QColor(80, 96, 118)),
                    opacity);
                const double strokeW = evalNumber(layer.paint, "circle-stroke-width", z, feat.get(), 0.0);
                const QColor strokeC = evalColor(layer.paint, "circle-stroke-color", z, feat.get(),
                                                 Qt::transparent);
                p.setBrush(color);
                p.setPen(strokeW > 0.0 ? QPen(strokeC, strokeW * pixelScale) : QPen(Qt::NoPen));
                const auto* pt = static_cast<const geom::Point*>(feat->geometry().get());
                p.drawEllipse(QPointF(pt->coordinate().x * scale, pt->coordinate().y * scale),
                              radius * pixelScale, radius * pixelScale);
            }
        }
    }

    if (drawLabels) {
        const QVector<StyledLabel> labels = extractLabels(tile, zoom, QStringLiteral("zh"), 120);
        const double textScale = std::max(1.0, labelScale);
        QVector<QRectF> placed;
        for (const StyledLabel& sl : labels) {
            const double px = (sl.x / std::max(1.0, sl.extent)) * tileSize;
            const double py = (sl.y / std::max(1.0, sl.extent)) * tileSize;
            QFont f = p.font();
            f.setPixelSize(std::max(8, static_cast<int>(std::lround(sl.fontSize * pixelScale * textScale))));
            f.setWeight(static_cast<QFont::Weight>(sl.fontWeight));
            p.setFont(f);
            const QFontMetricsF fm(f);
            const double w = fm.horizontalAdvance(sl.text);
            const double h = fm.height();
            const QRectF box(px - w * 0.5, py - h * 0.5, w, h);
            bool overlaps = false;
            for (const QRectF& ex : placed) {
                if (ex.intersects(box)) {
                    overlaps = true;
                    break;
                }
            }
            if (overlaps) {
                continue;
            }
            placed.append(box.adjusted(-2, -2, 2, 2));
            const QPointF baseline(box.left(), box.top() + fm.ascent());
            if (sl.haloWidth > 0.0 && sl.haloColor.alpha() > 0) {
                QPainterPath path;
                path.addText(baseline, f, sl.text);
                p.setPen(QPen(sl.haloColor, sl.haloWidth * pixelScale * textScale,
                              Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.setBrush(Qt::NoBrush);
                p.drawPath(path);
            }
            p.setPen(sl.textColor);
            p.setBrush(Qt::NoBrush);
            p.drawText(baseline, sl.text);
        }
    }

    p.end();
    return img;
}

QVector<StyledLabel> MapboxStyle::extractLabels(const format::MvtTile& tile, int zoom,
                                                const QString& preferredLang,
                                                int maxLabels) const
{
    QVector<StyledLabel> labels;
    const double z = static_cast<double>(zoom);

    // 先收集全部候选标签再按 (layerOrder DESC, sortKey ASC) 排序截断，避免高优先级要素被提前丢弃。
    for (int li = layers_.size() - 1; li >= 0; --li) {
        const Layer& layer = layers_.at(li);
        if (!layer.visible || layer.type != QLatin1String("symbol")) {
            continue;
        }
        if (z < layer.minzoom || z >= layer.maxzoom || layer.sourceLayer.isEmpty()) {
            continue;
        }
        const format::MvtLayer* mvtLayer = findLayer(tile, layer.sourceLayer);
        if (!mvtLayer || mvtLayer->features.isEmpty()) {
            continue;
        }
        const double extent = static_cast<double>(std::max<quint32>(1, mvtLayer->extent));
        const QJsonValue textField = layer.layout.value(QStringLiteral("text-field"));

        for (const auto& feat : mvtLayer->features) {
            if (!feat || !feat->geometry()) {
                continue;
            }
            const GeometryType gtype = feat->geometry()->type();
            Coordinate anchor;
            bool hasAnchor = false;
            if (gtype == GeometryType::Point) {
                anchor = static_cast<const geom::Point*>(feat->geometry().get())->coordinate();
                hasAnchor = true;
            } else if (gtype == GeometryType::LineString) {
                const auto& coords =
                    static_cast<const geom::LineString*>(feat->geometry().get())->coordinates();
                if (!coords.isEmpty()) {
                    anchor = lineMidpoint(coords);
                    hasAnchor = true;
                }
            } else if (gtype == GeometryType::MultiLineString) {
                const auto& lines =
                    static_cast<const geom::MultiLineString*>(feat->geometry().get())->lines();
                double bestLen = -1.0;
                const QVector<Coordinate>* bestLine = nullptr;
                for (const auto& coords : lines) {
                    double len = 0.0;
                    for (int i = 0; i + 1 < coords.size(); ++i) {
                        len += std::hypot(coords[i + 1].x - coords[i].x,
                                          coords[i + 1].y - coords[i].y);
                    }
                    if (!coords.isEmpty() && len > bestLen) {
                        bestLen = len;
                        bestLine = &coords;
                    }
                }
                if (bestLine) {
                    anchor = lineMidpoint(*bestLine);
                    hasAnchor = true;
                }
            }
            if (!hasAnchor || !matchesFilter(layer.filter, z, *feat)) {
                continue;
            }
            const QString text = resolveTextField(textField, z, *feat, preferredLang);
            if (text.isEmpty()) {
                continue;
            }
            const double textOpacity = evalNumber(layer.paint, "text-opacity", z, feat.get(), 1.0);
            if (textOpacity <= 0.01) {
                continue;
            }
            StyledLabel sl;
            sl.x = anchor.x;
            sl.y = anchor.y;
            sl.extent = extent;
            sl.text = text;
            sl.fontSize = std::clamp(evalNumber(layer.layout, "text-size", z, feat.get(), 13.0),
                                     9.0, 28.0);
            sl.fontWeight = fontWeightFromLayout(layer.layout, z, *feat);
            sl.textColor = applyOpacity(
                evalColor(layer.paint, "text-color", z, feat.get(), QColor(26, 36, 52)),
                textOpacity);
            // 遵循 GL 规范：默认光晕宽度为 0、颜色为透明。
            sl.haloWidth = std::max(0.0, evalNumber(layer.paint, "text-halo-width", z, feat.get(), 0.0));
            sl.haloColor = applyOpacity(
                evalColor(layer.paint, "text-halo-color", z, feat.get(), Qt::transparent),
                textOpacity);
            sl.layerOrder = li;
            if (layer.layout.contains(QStringLiteral("symbol-sort-key"))) {
                sl.sortKey = evalNumber(layer.layout, "symbol-sort-key", z, feat.get(), 0.0);
            } else {
                const QVariant rankVar = feat->property(QStringLiteral("rank"));
                sl.sortKey = rankVar.isValid() ? rankVar.toDouble() : 0.0;
            }
            sl.hasCustomStyle = true;
            labels.append(sl);
        }
    }

    std::sort(labels.begin(), labels.end(),
              [](const StyledLabel& a, const StyledLabel& b) {
                  if (a.layerOrder != b.layerOrder) {
                      return a.layerOrder > b.layerOrder;
                  }
                  if (a.sortKey != b.sortKey) {
                      return a.sortKey < b.sortKey;
                  }
                  return a.text < b.text;
              });
    if (maxLabels > 0 && labels.size() > maxLabels) {
        labels.resize(maxLabels);
    }
    return labels;
}

} // namespace style
} // namespace maplite
