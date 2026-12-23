#include "maplite/style/RasterStyle.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QStringList>
#include <limits>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace style {
namespace {
QColor interpolateColor(const QColor& a, const QColor& b, double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t,
                            a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}
QString colorToString(const QColor& c) { return c.name(QColor::HexArgb); }
QColor colorFromString(const QString& s) { return QColor(s); }
} // namespace

void RasterStyle::setColorRamp(const QVector<RasterColorStop>& stops)
{
    ramp_ = stops;
    std::stable_sort(ramp_.begin(), ramp_.end(),
                     [](const RasterColorStop& a, const RasterColorStop& b) {
                         return a.value < b.value;
                     });
}

void RasterStyle::setPercentClip(double percent)
{
    percentClip_ = std::clamp(percent, 0.0, 49.0);
}

void RasterStyle::setStdDevCount(double count)
{
    stdDevCount_ = std::clamp(count, 0.0, 10.0);
}

void RasterStyle::setMinMax(double lo, double hi)
{
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
        return;
    }
    if (lo > hi) std::swap(lo, hi);
    rangeLow_ = lo;
    rangeHigh_ = hi;
    hasExplicitRange_ = true;
}

void RasterStyle::setBrightness(double brightness)
{
    brightness_ = std::clamp(brightness, -1.0, 1.0);
}

void RasterStyle::setContrast(double contrast)
{
    contrast_ = std::clamp(contrast, -1.0, 1.0);
}

void RasterStyle::setGamma(double gamma)
{
    gamma_ = std::clamp(gamma, 0.1, 10.0);
}

void RasterStyle::setNodata(double value, bool enabled)
{
    nodataValue_ = value;
    nodataEnabled_ = enabled;
}

void RasterStyle::setOpacity(double opacity)
{
    opacity_ = std::clamp(opacity, 0.0, 1.0);
}

RasterStats RasterStyle::computeStats(const QVector<float>& values, double percentileClip)
{
    RasterStats s;
    QVector<float> sorted;
    sorted.reserve(values.size());
    for (float v : values) {
        if (std::isfinite(v)) {
            sorted.append(v);
        }
    }
    if (sorted.isEmpty()) {
        return s;
    }
    std::sort(sorted.begin(), sorted.end());
    s.min = sorted.first();
    s.max = sorted.last();
    double sum = 0.0;
    for (float v : sorted) sum += v;
    s.mean = sum / sorted.size();
    double sq = 0.0;
    for (float v : sorted) {
        const double d = v - s.mean;
        sq += d * d;
    }
    s.stdDev = std::sqrt(sq / sorted.size());
    const double p = std::clamp(percentileClip, 0.0, 49.0) / 100.0;
    const int loIdx = std::clamp(static_cast<int>(std::floor(p * (static_cast<int>(sorted.size()) - 1))),
                                 0, static_cast<int>(sorted.size()) - 1);
    const int hiIdx = std::clamp(static_cast<int>(std::ceil((1.0 - p) * (static_cast<int>(sorted.size()) - 1))),
                                 0, static_cast<int>(sorted.size()) - 1);
    s.percentileLow = sorted.at(loIdx);
    s.percentileHigh = sorted.at(hiIdx);
    return s;
}

QColor RasterStyle::mapValue(double value, const RasterStats& range) const
{
    if (ramp_.isEmpty()) {
        const double t = std::clamp((value - range.min) / std::max(1e-9, range.max - range.min),
                                    0.0, 1.0);
        const int v = static_cast<int>(std::lround(t * 255.0));
        return QColor(v, v, v, 255);
    }
    if (ramp_.size() == 1) {
        return ramp_.first().color;
    }
    if (value <= ramp_.first().value) return ramp_.first().color;
    if (value >= ramp_.last().value) return ramp_.last().color;
    for (int i = 0; i + 1 < ramp_.size(); ++i) {
        const auto& a = ramp_.at(i);
        const auto& b = ramp_.at(i + 1);
        if (value >= a.value && value <= b.value) {
            const double t = (value - a.value) / std::max(1e-9, b.value - a.value);
            return interpolateColor(a.color, b.color, t);
        }
    }
    return ramp_.last().color;
}

QImage RasterStyle::apply(const QImage& source) const
{
    if (source.isNull()) {
        return QImage();
    }
    const QImage src = source.convertToFormat(QImage::Format_ARGB32);
    const int w = src.width();
    const int h = src.height();
    QVector<float> vals;
    vals.reserve(w * h);
    QVector<bool> transparentMask;
    transparentMask.reserve(w * h);
    for (int y = 0; y < h; ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(src.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb p = line[x];
            if (qAlpha(p) == 0) {
                vals.append(std::numeric_limits<float>::quiet_NaN());
                transparentMask.append(true);
                continue;
            }
            double v = 0.0;
            switch (band_) {
            case BandSource::Red: v = qRed(p); break;
            case BandSource::Green: v = qGreen(p); break;
            case BandSource::Blue: v = qBlue(p); break;
            default: v = 0.299 * qRed(p) + 0.587 * qGreen(p) + 0.114 * qBlue(p); break;
            }
            if (nodataEnabled_ && std::abs(v - nodataValue_) < 1e-6) {
                vals.append(std::numeric_limits<float>::quiet_NaN());
                transparentMask.append(true);
            } else {
                vals.append(static_cast<float>(v));
                transparentMask.append(false);
            }
        }
    }
    const RasterStats stats = computeStats(vals, percentClip_);
    double lo = stats.min;
    double hi = stats.max;
    if (hasExplicitRange_) {
        lo = rangeLow_;
        hi = rangeHigh_;
    } else if (mode_ == StretchMode::PercentClip) {
        lo = stats.percentileLow;
        hi = stats.percentileHigh;
    } else if (mode_ == StretchMode::StdDev) {
        lo = stats.mean - stdDevCount_ * stats.stdDev;
        hi = stats.mean + stdDevCount_ * stats.stdDev;
    }
    const double span = std::max(1e-9, hi - lo);
    QImage out(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int idx = y * w + x;
            if (transparentMask.at(idx) || !std::isfinite(vals.at(idx))) {
                line[x] = qRgba(0, 0, 0, 0);
                continue;
            }
            double v = vals.at(idx);
            const double normalized = std::clamp((v - lo) / span, 0.0, 1.0);
            v = lo + normalized * span;
            RasterStats localRange = stats;
            if (ramp_.isEmpty()) {
                localRange.min = lo;
                localRange.max = hi;
                QColor c = mapValue(v, localRange);
                double r = c.redF(), g = c.greenF(), b = c.blueF();
                if (invert_) { r = 1.0 - r; g = 1.0 - g; b = 1.0 - b; }
                const double cFactor = 1.0 + contrast_;
                r = (r - 0.5) * cFactor + 0.5 + brightness_;
                g = (g - 0.5) * cFactor + 0.5 + brightness_;
                b = (b - 0.5) * cFactor + 0.5 + brightness_;
                r = std::pow(std::clamp(r, 0.0, 1.0), 1.0 / gamma_);
                g = std::pow(std::clamp(g, 0.0, 1.0), 1.0 / gamma_);
                b = std::pow(std::clamp(b, 0.0, 1.0), 1.0 / gamma_);
                line[x] = qRgba(static_cast<int>(std::lround(r * 255.0)),
                                static_cast<int>(std::lround(g * 255.0)),
                                static_cast<int>(std::lround(b * 255.0)),
                                static_cast<int>(std::lround(opacity_ * 255.0)));
            } else {
                QColor c = mapValue(v, localRange);
                double r = c.redF(), g = c.greenF(), b = c.blueF();
                if (invert_) { r = 1.0 - r; g = 1.0 - g; b = 1.0 - b; }
                const double cFactor = 1.0 + contrast_;
                r = std::pow(std::clamp((r - 0.5) * cFactor + 0.5 + brightness_, 0.0, 1.0), 1.0 / gamma_);
                g = std::pow(std::clamp((g - 0.5) * cFactor + 0.5 + brightness_, 0.0, 1.0), 1.0 / gamma_);
                b = std::pow(std::clamp((b - 0.5) * cFactor + 0.5 + brightness_, 0.0, 1.0), 1.0 / gamma_);
                line[x] = qRgba(static_cast<int>(std::lround(r * 255.0)),
                                static_cast<int>(std::lround(g * 255.0)),
                                static_cast<int>(std::lround(b * 255.0)),
                                static_cast<int>(std::lround(c.alphaF() * opacity_ * 255.0)));
            }
        }
    }
    return out;
}

QJsonObject RasterStyle::toJson() const
{
    QJsonObject o;
    QJsonArray ramp;
    for (const auto& s : ramp_) {
        ramp.append(QJsonObject{{QStringLiteral("value"), s.value},
                                {QStringLiteral("color"), colorToString(s.color)}});
    }
    o.insert(QStringLiteral("colorRamp"), ramp);
    o.insert(QStringLiteral("stretchMode"), static_cast<int>(mode_));
    o.insert(QStringLiteral("percentClip"), percentClip_);
    o.insert(QStringLiteral("stdDevCount"), stdDevCount_);
    if (hasExplicitRange_) {
        o.insert(QStringLiteral("min"), rangeLow_);
        o.insert(QStringLiteral("max"), rangeHigh_);
    }
    o.insert(QStringLiteral("band"), static_cast<int>(band_));
    o.insert(QStringLiteral("brightness"), brightness_);
    o.insert(QStringLiteral("contrast"), contrast_);
    o.insert(QStringLiteral("gamma"), gamma_);
    o.insert(QStringLiteral("invert"), invert_);
    o.insert(QStringLiteral("opacity"), opacity_);
    if (nodataEnabled_) {
        o.insert(QStringLiteral("nodata"), nodataValue_);
    }
    return o;
}

RasterStyle RasterStyle::fromJson(const QJsonObject& obj)
{
    RasterStyle st;
    QVector<RasterColorStop> ramp;
    for (const QJsonValue& v : obj.value(QStringLiteral("colorRamp")).toArray()) {
        const QJsonObject so = v.toObject();
        ramp.append(RasterColorStop{so.value(QStringLiteral("value")).toDouble(),
                                    colorFromString(so.value(QStringLiteral("color")).toString())});
    }
    st.setColorRamp(ramp);
    st.setStretchMode(static_cast<StretchMode>(obj.value(QStringLiteral("stretchMode")).toInt(0)));
    st.setPercentClip(obj.value(QStringLiteral("percentClip")).toDouble(2.0));
    st.setStdDevCount(obj.value(QStringLiteral("stdDevCount")).toDouble(2.0));
    if (obj.contains(QStringLiteral("min")) && obj.contains(QStringLiteral("max"))) {
        st.setMinMax(obj.value(QStringLiteral("min")).toDouble(),
                     obj.value(QStringLiteral("max")).toDouble());
    }
    st.setBandSource(static_cast<BandSource>(obj.value(QStringLiteral("band")).toInt(0)));
    st.setBrightness(obj.value(QStringLiteral("brightness")).toDouble(0.0));
    st.setContrast(obj.value(QStringLiteral("contrast")).toDouble(0.0));
    st.setGamma(obj.value(QStringLiteral("gamma")).toDouble(1.0));
    st.setInvert(obj.value(QStringLiteral("invert")).toBool(false));
    st.setOpacity(obj.value(QStringLiteral("opacity")).toDouble(1.0));
    if (obj.contains(QStringLiteral("nodata"))) {
        st.setNodata(obj.value(QStringLiteral("nodata")).toDouble(), true);
    }
    return st;
}

float DataTile::at(int band, int x, int y) const
{
    if (!isValid() || band < 0 || band >= bands || x < 0 || x >= width || y < 0 || y >= height) {
        return std::numeric_limits<float>::quiet_NaN();
    }
    return values.at(band * width * height + y * width + x);
}

void DataTile::setAt(int band, int x, int y, float value)
{
    if (!isValid() || band < 0 || band >= bands || x < 0 || x >= width || y < 0 || y >= height) {
        return;
    }
    values[band * width * height + y * width + x] = value;
}

bool DataTile::sample(const Coordinate& coord, int band, float* out) const
{
    if (!isValid() || !extent.isValid() || !coord.isFinite() || band < 0 || band >= bands) {
        return false;
    }
    if (coord.x < extent.minX || coord.x > extent.maxX || coord.y < extent.minY
        || coord.y > extent.maxY) {
        return false;
    }
    const double u = (coord.x - extent.minX) / std::max(1e-12, extent.width());
    const double v = (extent.maxY - coord.y) / std::max(1e-12, extent.height());
    int x = std::clamp(static_cast<int>(std::floor(u * width)), 0, width - 1);
    int y = std::clamp(static_cast<int>(std::floor(v * height)), 0, height - 1);
    const float val = at(band, x, y);
    if (!std::isfinite(val)) {
        return false;
    }
    if (out) *out = val;
    return true;
}

QImage DataTile::toImage() const
{
    if (!isValid()) {
        return QImage();
    }
    float lo = std::numeric_limits<float>::max();
    float hi = -std::numeric_limits<float>::max();
    for (float v : values) {
        if (std::isfinite(v) && std::abs(static_cast<double>(v) - nodata) > 1e-6) {
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    }
    if (!(hi > lo)) {
        hi = lo + 1.0f;
    }
    QImage img(width, height, QImage::Format_ARGB32);
    for (int y = 0; y < height; ++y) {
        auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const float v = at(0, x, y);
            if (!std::isfinite(v) || std::abs(static_cast<double>(v) - nodata) < 1e-6) {
                line[x] = qRgba(0, 0, 0, 0);
                continue;
            }
            const int g = static_cast<int>(std::lround((v - lo) / (hi - lo) * 255.0));
            const int r = bands > 1 && std::isfinite(at(1, x, y))
                ? static_cast<int>(std::lround((at(1, x, y) - lo) / (hi - lo) * 255.0)) : g;
            const int b = bands > 2 && std::isfinite(at(2, x, y))
                ? static_cast<int>(std::lround((at(2, x, y) - lo) / (hi - lo) * 255.0)) : g;
            line[x] = qRgba(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255), 255);
        }
    }
    return img;
}

} // namespace style
} // namespace maplite

namespace maplite {
namespace style {

DataTile RasterOps::binary(const DataTile& a, const QString& op, const DataTile& b)
{
    if (!a.isValid() || !b.isValid() || a.width != b.width || a.height != b.height
        || a.bands != b.bands) {
        return DataTile();
    }
    DataTile out = a;
    for (int i = 0; i < a.values.size(); ++i) {
        const float x = a.values.at(i);
        const float y = b.values.at(i);
        if (!std::isfinite(x) || !std::isfinite(y)) {
            out.values[i] = std::numeric_limits<float>::quiet_NaN();
            continue;
        }
        float r = 0.0f;
        if (op == QLatin1String("add")) r = x + y;
        else if (op == QLatin1String("sub")) r = x - y;
        else if (op == QLatin1String("mul")) r = x * y;
        else if (op == QLatin1String("div")) r = std::abs(y) < 1e-12f ? std::numeric_limits<float>::quiet_NaN() : x / y;
        else if (op == QLatin1String("min")) r = std::min(x, y);
        else if (op == QLatin1String("max")) r = std::max(x, y);
        else return DataTile();
        out.values[i] = r;
    }
    return out;
}

DataTile RasterOps::scalar(const DataTile& a, const QString& op, double value)
{
    if (!a.isValid()) return DataTile();
    DataTile out = a;
    const float v = static_cast<float>(value);
    for (float& x : out.values) {
        if (!std::isfinite(x)) continue;
        if (op == QLatin1String("add")) x += v;
        else if (op == QLatin1String("sub")) x -= v;
        else if (op == QLatin1String("mul")) x *= v;
        else if (op == QLatin1String("div")) x = std::abs(v) < 1e-12f ? std::numeric_limits<float>::quiet_NaN() : x / v;
        else if (op == QLatin1String("min")) x = std::min(x, v);
        else if (op == QLatin1String("max")) x = std::max(x, v);
        else return DataTile();
    }
    return out;
}

DataTile RasterOps::affineTransform(const DataTile& src, double scaleX, double scaleY,
                                    double rotationDeg, double translateX, double translateY,
                                    int outWidth, int outHeight)
{
    DataTile out;
    if (!src.isValid() || outWidth <= 0 || outHeight <= 0 || std::abs(scaleX) < 1e-12
        || std::abs(scaleY) < 1e-12) {
        return out;
    }
    out.width = outWidth;
    out.height = outHeight;
    out.bands = src.bands;
    out.extent = src.extent;
    out.bands = src.bands;
    out.projection = src.projection;
    out.nodata = src.nodata;
    out.bandNames = src.bandNames;
    out.values.resize(static_cast<int>(outWidth) * outHeight * src.bands);
    const double rad = -rotationDeg * 3.14159265358979323846 / 180.0;
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    for (int y = 0; y < outHeight; ++y) {
        for (int x = 0; x < outWidth; ++x) {
            // 前进变换：out = R * (scale * src) + translate；逆变换求源坐标（以中心为基准）。
            const double px = x + 0.5 - outWidth * 0.5 - translateX;
            const double py = y + 0.5 - outHeight * 0.5 - translateY;
            const double rx = c * px - s * py;
            const double ry = s * px + c * py;
            const double sx = rx / scaleX + src.width * 0.5;
            const double sy = ry / scaleY + src.height * 0.5;
            for (int b = 0; b < src.bands; ++b) {
                const int ox = static_cast<int>(std::floor(sx));
                const int oy = static_cast<int>(std::floor(sy));
                if (ox < 0 || oy < 0 || ox >= src.width || oy >= src.height) {
                    out.setAt(b, x, y, std::numeric_limits<float>::quiet_NaN());
                } else {
                    out.setAt(b, x, y, src.at(b, ox, oy));
                }
            }
        }
    }
    return out;
}

DataTile RasterOps::filter(const DataTile& src, const QString& kind, double amount)
{
    if (!src.isValid()) return DataTile();
    DataTile out = src;
    const int n = src.width * src.height;
    if (kind == QLatin1String("invert")) {
        float lo = std::numeric_limits<float>::max(), hi = -std::numeric_limits<float>::max();
        for (float v : src.values) if (std::isfinite(v)) { lo = std::min(lo, v); hi = std::max(hi, v); }
        for (float& v : out.values) if (std::isfinite(v)) v = lo + hi - v;
    } else if (kind == QLatin1String("brightness")) {
        const float a = static_cast<float>(amount);
        for (float& v : out.values) if (std::isfinite(v)) v += a;
    } else if (kind == QLatin1String("contrast")) {
        const float f = static_cast<float>(1.0 + amount);
        float mean = 0.0f; int count = 0;
        for (float v : src.values) if (std::isfinite(v)) { mean += v; ++count; }
        if (count > 0) mean /= count;
        for (float& v : out.values) if (std::isfinite(v)) v = (v - mean) * f + mean;
    } else if (kind == QLatin1String("grayscale")) {
        if (src.bands >= 3) {
            out.bands = 1;
            out.values.resize(n);
            for (int i = 0; i < n; ++i) {
                out.values[i] = 0.299f * src.at(0, i % src.width, i / src.width)
                    + 0.587f * src.at(1, i % src.width, i / src.width)
                    + 0.114f * src.at(2, i % src.width, i / src.width);
            }
        }
    } else if (kind == QLatin1String("boxblur")) {
        const int r = std::clamp(static_cast<int>(std::lround(amount)), 1, 8);
        for (int b = 0; b < src.bands; ++b) {
            for (int y = 0; y < src.height; ++y) {
                for (int x = 0; x < src.width; ++x) {
                    double sum = 0.0; int count = 0;
                    for (int dy = -r; dy <= r; ++dy) {
                        for (int dx = -r; dx <= r; ++dx) {
                            const int nx = x + dx, ny = y + dy;
                            if (nx < 0 || ny < 0 || nx >= src.width || ny >= src.height) continue;
                            const float v = src.at(b, nx, ny);
                            if (std::isfinite(v)) { sum += v; ++count; }
                        }
                    }
                    out.setAt(b, x, y, count > 0 ? static_cast<float>(sum / count)
                                                  : std::numeric_limits<float>::quiet_NaN());
                }
            }
        }
    } else {
        return DataTile();
    }
    return out;
}

DataTile RasterOps::fractal(int width, int height, int seed, double roughness, int octaves)
{
    DataTile out;
    if (width <= 0 || height <= 0) return out;
    out.width = width;
    out.height = height;
    out.bands = 1;
    out.extent = Extent(0, 0, width, height);
    out.values.resize(width * height);
    auto hash = [&](int x, int y, int o) {
        quint32 h = static_cast<quint32>(seed) * 374761393u + static_cast<quint32>(x) * 668265263u
            + static_cast<quint32>(y) * 2147483647u + static_cast<quint32>(o) * 1274126177u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<double>((h ^ (h >> 16)) & 0xFFFFu) / 65535.0;
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            double value = 0.0, amp = 1.0, norm = 0.0;
            for (int o = 0; o < std::max(1, octaves); ++o) {
                const int scale = 1 << (o + 2);
                const int gx = x * scale / width;
                const int gy = y * scale / height;
                const double fx = (static_cast<double>(x) * scale / width) - gx;
                const double fy = (static_cast<double>(y) * scale / height) - gy;
                const double v00 = hash(gx, gy, o), v10 = hash(gx + 1, gy, o);
                const double v01 = hash(gx, gy + 1, o), v11 = hash(gx + 1, gy + 1, o);
                const double top = v00 + (v10 - v00) * fx;
                const double bottom = v01 + (v11 - v01) * fx;
                value += (top + (bottom - top) * fy) * amp;
                norm += amp;
                amp *= roughness;
            }
            out.values[y * width + x] = static_cast<float>(norm > 0 ? value / norm : 0.0);
        }
    }
    return out;
}

QVector<QVector<Coordinate>> RasterOps::contours(const DataTile& tile, double interval,
                                                 double base)
{
    QVector<QVector<Coordinate>> lines;
    if (!tile.isValid() || interval <= 0.0 || tile.width < 2 || tile.height < 2) return lines;
    const Extent ext = tile.extent;
    const double dxCell = ext.width() / (tile.width - 1);
    const double dyCell = ext.height() / (tile.height - 1);
    auto coordAt = [&](double gx, double gy) {
        return Coordinate(ext.minX + gx * dxCell, ext.maxY - gy * dyCell);
    };
    for (int y = 0; y + 1 < tile.height; ++y) {
        for (int x = 0; x + 1 < tile.width; ++x) {
            const float v[4] = {tile.at(0, x, y), tile.at(0, x + 1, y),
                                tile.at(0, x + 1, y + 1), tile.at(0, x, y + 1)};
            if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])
                || !std::isfinite(v[3])) continue;
            const double lo = *std::min_element(v, v + 4);
            const double hi = *std::max_element(v, v + 4);
            const int kStart = static_cast<int>(std::ceil((lo - base) / interval));
            const int kEnd = static_cast<int>(std::floor((hi - base) / interval));
            for (int k = kStart; k <= kEnd; ++k) {
                const double level = base + k * interval;
                if (level < lo || level > hi) continue;
                auto edgePoint = [&](int a, int b, const Coordinate& ca, const Coordinate& cb) {
                    const float va = v[a], vb = v[b];
                    if (std::abs(vb - va) < 1e-12f) return ca;
                    double t = (level - va) / (vb - va);
                    t = std::clamp(t, 0.0, 1.0);
                    return Coordinate(ca.x + (cb.x - ca.x) * t, ca.y + (cb.y - ca.y) * t);
                };
                const Coordinate c0 = coordAt(x, y), c1 = coordAt(x + 1, y);
                const Coordinate c2 = coordAt(x + 1, y + 1), c3 = coordAt(x, y + 1);
                QVector<Coordinate> pts;
                if ((v[0] < level) != (v[1] < level)) pts.append(edgePoint(0, 1, c0, c1));
                if ((v[1] < level) != (v[2] < level)) pts.append(edgePoint(1, 2, c1, c2));
                if ((v[2] < level) != (v[3] < level)) pts.append(edgePoint(2, 3, c2, c3));
                if ((v[3] < level) != (v[0] < level)) pts.append(edgePoint(3, 0, c3, c0));
                if (pts.size() >= 2) {
                    lines.append(QVector<Coordinate>{pts.at(0), pts.at(1)});
                }
            }
        }
    }
    return lines;
}

QVector<quint8> RasterOps::regionGrow(const DataTile& tile, int seedX, int seedY, double tolerance)
{
    QVector<quint8> mask;
    if (!tile.isValid() || seedX < 0 || seedY < 0 || seedX >= tile.width || seedY >= tile.height) {
        return mask;
    }
    mask.resize(tile.width * tile.height);
    mask.fill(0);
    const float seedVal = tile.at(0, seedX, seedY);
    if (!std::isfinite(seedVal)) return mask;
    QVector<QPair<int, int>> stack;
    stack.append({seedX, seedY});
    mask[seedY * tile.width + seedX] = 1;
    const int dx[4] = {1, -1, 0, 0};
    const int dy[4] = {0, 0, 1, -1};
    while (!stack.isEmpty()) {
        const auto p = stack.takeLast();
        for (int k = 0; k < 4; ++k) {
            const int nx = p.first + dx[k], ny = p.second + dy[k];
            if (nx < 0 || ny < 0 || nx >= tile.width || ny >= tile.height) continue;
            const int idx = ny * tile.width + nx;
            if (mask[idx]) continue;
            const float v = tile.at(0, nx, ny);
            if (!std::isfinite(v) || std::abs(v - seedVal) > tolerance) continue;
            mask[idx] = 1;
            stack.append({nx, ny});
        }
    }
    return mask;
}

DataTile RasterOps::resampleNearest(const DataTile& src, int outWidth, int outHeight,
                                    float fillValue)
{
    DataTile out;
    if (!src.isValid() || outWidth <= 0 || outHeight <= 0) return out;
    out.width = outWidth;
    out.height = outHeight;
    out.bands = src.bands;
    out.extent = src.extent;
    out.projection = src.projection;
    out.nodata = src.nodata;
    out.bandNames = src.bandNames;
    out.values.resize(outWidth * outHeight * src.bands);
    for (int y = 0; y < outHeight; ++y) {
        for (int x = 0; x < outWidth; ++x) {
            int sx = outWidth > 1 ? static_cast<int>(std::lround(
                static_cast<double>(x) * (src.width - 1) / (outWidth - 1))) : 0;
            int sy = outHeight > 1 ? static_cast<int>(std::lround(
                static_cast<double>(y) * (src.height - 1) / (outHeight - 1))) : 0;
            sx = std::clamp(sx, 0, src.width - 1);
            sy = std::clamp(sy, 0, src.height - 1);
            for (int b = 0; b < src.bands; ++b) {
                const float v = src.at(b, sx, sy);
                out.setAt(b, x, y, std::isfinite(v) ? v : fillValue);
            }
        }
    }
    return out;
}

QImage RasterStyle::hillshade(const DataTile& dem, double azimuthDeg, double altitudeDeg,
                              double zFactor)
{
    if (!dem.isValid()) return QImage();
    const int w = dem.width, h = dem.height;
    QImage out(w, h, QImage::Format_ARGB32);
    const double az = azimuthDeg * 3.14159265358979323846 / 180.0;
    const double alt = std::clamp(altitudeDeg, 1.0, 89.0) * 3.14159265358979323846 / 180.0;
    const double lx = std::sin(az) * std::cos(alt);
    const double ly = std::cos(az) * std::cos(alt);
    const double lz = std::sin(alt);
    const double dx = dem.extent.isValid() && w > 1 ? dem.extent.width() / (w - 1) : 1.0;
    const double dy = dem.extent.isValid() && h > 1 ? dem.extent.height() / (h - 1) : 1.0;
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const float c = dem.at(0, x, y);
            if (!std::isfinite(c)) {
                line[x] = qRgba(0, 0, 0, 0);
                continue;
            }
            const int xl = std::max(0, x - 1), xr = std::min(w - 1, x + 1);
            const int yu = std::max(0, y - 1), yd = std::min(h - 1, y + 1);
            const double dzdx = (dem.at(0, xr, y) - dem.at(0, xl, y)) / (dx * std::max(1, xr - xl)) * zFactor;
            const double dzdy = (dem.at(0, x, yd) - dem.at(0, x, yu)) / (dy * std::max(1, yd - yu)) * zFactor;
            // 法线 (-dzdx, -dzdy, 1)
            const double nx = -dzdx, ny = -dzdy, nz = 1.0;
            const double norm = std::sqrt(nx * nx + ny * ny + nz * nz);
            double shade = (nx * lx + ny * ly + nz * lz) / std::max(1e-9, norm);
            shade = std::clamp(shade, 0.0, 1.0);
            // small ambient
            const int v = static_cast<int>(std::lround(std::clamp(0.15 + shade * 0.85, 0.0, 1.0) * 255.0));
            line[x] = qRgba(v, v, v, 255);
        }
    }
    return out;
}

QImage RasterStyle::flood(const DataTile& dem, double waterLevel, const QColor& waterColor,
                          bool translucentAbove)
{
    if (!dem.isValid()) return QImage();
    const int w = dem.width, h = dem.height;
    float lo = std::numeric_limits<float>::max(), hi = -std::numeric_limits<float>::max();
    for (float v : dem.values) if (std::isfinite(v)) { lo = std::min(lo, v); hi = std::max(hi, v); }
    if (!(hi > lo)) hi = lo + 1.0f;
    QImage out(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const float v = dem.at(0, x, y);
            if (!std::isfinite(v)) {
                line[x] = qRgba(0, 0, 0, 0);
                continue;
            }
            if (v <= waterLevel) {
                line[x] = qPremultiply(waterColor.rgba());
            } else {
                const double t = std::clamp((v - waterLevel) / std::max(1e-9, hi - waterLevel), 0.0, 1.0);
                const int g = static_cast<int>(std::lround(80 + t * 140));
                const int alpha = translucentAbove ? 160 : 255;
                line[x] = qRgba(g, static_cast<int>(g * 0.9), static_cast<int>(g * 0.7), alpha);
            }
        }
    }
    return out;
}

} // namespace style
} // namespace maplite
