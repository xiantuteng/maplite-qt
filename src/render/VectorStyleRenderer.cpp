#include "maplite/render/VectorStyleRenderer.h"

#include "maplite/core/Map.h"
#include "maplite/core/View.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/source/VectorSource.h"

#include <QBrush>
#include <QByteArray>
#include <QColor>
#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QPainterPath>
#include <QPen>
#include <queue>
#include <QUrl>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace render {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRadToDeg = 180.0 / kPi;

QPointF rotatePoint(const QPointF& p, double rad)
{
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    return QPointF(p.x() * c - p.y() * s, p.x() * s + p.y() * c);
}

QFont textFont(const style::TextStyle& t)
{
    QFont f(t.fontFamily);
    const int px = std::max(1, static_cast<int>(std::lround(t.fontSize * std::max(0.01f, t.scale))));
    f.setPixelSize(px);
    f.setBold(t.bold);
    f.setItalic(t.italic);
    return f;
}

QColor textGlyphColor(const style::TextStyle& t)
{
    return t.fill ? t.fill->color : t.color;
}

QBrush fillBrush(const style::Fill& fill)
{
    if (!fill.pattern.isNull()) {
        return QBrush(fill.pattern);
    }
    return QBrush(fill.color);
}

bool fillVisible(const style::Fill& fill)
{
    if (!fill.pattern.isNull()) {
        return true;
    }
    return fill.color.isValid() && fill.color.alpha() > 0;
}

bool makePen(const style::Stroke& stroke, QPen* out)
{
    if (!(stroke.width > 0.0f) || !stroke.color.isValid() || stroke.color.alpha() <= 0) {
        return false;
    }
    QPen pen(stroke.color);
    const qreal w = static_cast<qreal>(stroke.width);
    pen.setWidthF(w);
    pen.setCapStyle(stroke.lineCap);
    pen.setJoinStyle(stroke.lineJoin);
    pen.setMiterLimit(std::max<qreal>(1.0, static_cast<qreal>(stroke.miterLimit)));
    if (!stroke.lineDash.isEmpty()) {
        QVector<qreal> pattern;
        pattern.reserve(stroke.lineDash.size() * 2);
        for (float d : stroke.lineDash) {
            pattern.append(std::max<qreal>(0.01, static_cast<qreal>(d) / w));
        }
        if (pattern.size() % 2 == 1) {
            pattern += pattern;
        }
        pen.setDashPattern(pattern);
        if (stroke.lineDashOffset != 0.0f) {
            pen.setDashOffset(static_cast<qreal>(stroke.lineDashOffset) / w);
        }
    }
    *out = pen;
    return true;
}

void drawPathWithStyle(QPainter& p, const QPainterPath& path,
                       const std::optional<style::Fill>& fill,
                       const std::optional<style::Stroke>& stroke)
{
    if (fill && fillVisible(*fill)) {
        p.setPen(Qt::NoPen);
        p.setBrush(fillBrush(*fill));
        p.drawPath(path);
    }
    QPen pen;
    if (stroke && makePen(*stroke, &pen)) {
        p.setBrush(Qt::NoBrush);
        p.setPen(pen);
        p.drawPath(path);
    }
}

QHash<QString, QImage>& iconImageCache()
{
    static QHash<QString, QImage> cache;
    return cache;
}

QImage tintImage(const QImage& source, const QColor& color)
{
    QImage tinted(source.size(), QImage::Format_ARGB32_Premultiplied);
    tinted.setDevicePixelRatio(source.devicePixelRatio());
    tinted.fill(Qt::transparent);
    QPainter p(&tinted);
    p.drawImage(0, 0, source);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(tinted.rect(), color);
    p.end();
    return tinted;
}

QImage decodeImageBytes(const QByteArray& bytes)
{
    QImage img;
    if (!img.loadFromData(bytes)) {
        return QImage();
    }
    return img;
}

QImage loadSourceImage(const QString& rawSrc)
{
    const QString src = rawSrc.trimmed();
    if (src.isEmpty()) {
        return QImage();
    }
    const QString lower = src.toLower();
    if (lower.startsWith(QStringLiteral("data:"))) {
        const int comma = src.indexOf(QLatin1Char(','));
        if (comma < 0) {
            return QImage();
        }
        const QString header = src.left(comma);
        QByteArray payload = src.mid(comma + 1).toLatin1();
        if (header.contains(QStringLiteral(";base64"), Qt::CaseInsensitive)) {
            payload = QByteArray::fromBase64(payload);
        } else {
            payload = QByteArray::fromPercentEncoding(payload);
        }
        return decodeImageBytes(payload);
    }
    if (lower.startsWith(QStringLiteral("qrc:/"))) {
        QImage img(src.mid(4));
        if (!img.isNull()) {
            return img;
        }
    }
    if (lower.startsWith(QStringLiteral("file:"))) {
        const QString local = QUrl(src).toLocalFile();
        QImage img(local);
        if (!img.isNull()) {
            return img;
        }
    }
    QImage img(src);
    return img;
}

QImage resolveIconImage(const style::IconStyle& icon, const QImage& baseImage, const QString& cacheKey)
{
    if (cacheKey.isEmpty()) {
        if (baseImage.isNull()) {
            return QImage();
        }
        return icon.color.isValid() ? tintImage(baseImage, icon.color) : baseImage;
    }
    QHash<QString, QImage>& cache = iconImageCache();
    auto it = cache.find(cacheKey);
    if (it != cache.end()) {
        return it.value();
    }
    QImage img = baseImage;
    if (img.isNull()) {
        img = loadSourceImage(icon.src);
    }
    if (img.isNull()) {
        return QImage();
    }
    if (icon.color.isValid()) {
        img = tintImage(img, icon.color);
    }
    if (cache.size() >= 256) {
        cache.clear();
    }
    cache.insert(cacheKey, img);
    return img;
}

QImage iconImageForStyle(const style::IconStyle& icon)
{
    QString key;
    if (icon.image.isNull()) {
        if (icon.src.trimmed().isEmpty()) {
            return QImage();
        }
        key = icon.src + QLatin1Char('|')
            + (icon.color.isValid() ? QString::number(icon.color.rgba(), 16)
                                    : QStringLiteral("-"));
    } else if (icon.color.isValid()) {
        // 内存图片着色结果按图片 cacheKey + 颜色缓存，避免逐帧重复着色。
        key = QStringLiteral("mem:%1|%2")
                  .arg(icon.image.cacheKey())
                  .arg(icon.color.rgba(), 0, 16);
    }
    return resolveIconImage(icon, icon.image, key);
}

// ---------------------------------------------------------------------------
// Geometry projection helpers
// ---------------------------------------------------------------------------

double elevationZAt(const Coordinate& c, const VectorStyleRenderContext& ctx)
{
    if (!ctx.elevationSampler) {
        return 0.0;
    }
    double z = 0.0;
    if (ctx.elevationSampler(c, &z) && std::isfinite(z)) {
        return z;
    }
    return 0.0;
}

bool projectCoord(const Coordinate& c, const VectorStyleRenderContext& ctx, QPointF* out)
{
    Coordinate shifted = c;
    if (ctx.worldOffsetX != 0.0) {
        shifted.x += ctx.worldOffsetX;
    }
    return VectorStyleRenderer::projectPoint(shifted, ctx.origin, ctx.mvp, ctx.viewport, out,
                                             elevationZAt(c, ctx));
}

QPointF projectOrInvalid(const Coordinate& c, const VectorStyleRenderContext& ctx, bool* ok)
{
    QPointF out;
    const bool projected = projectCoord(c, ctx, &out);
    if (ok) {
        *ok = projected;
    }
    return out;
}

double effDrapeStep(const VectorStyleRenderContext& ctx)
{
    if (ctx.drapeStep > 0.0) {
        return ctx.drapeStep;
    }
    return std::max(1e-9, ctx.resolution * 8.0);
}

QVector<Coordinate> densifyCoordinates(const QVector<Coordinate>& coords,
                                       const VectorStyleRenderContext& ctx)
{
    if (!ctx.elevationSampler || coords.size() < 2) {
        return coords;
    }
    const double step = effDrapeStep(ctx);
    QVector<Coordinate> out;
    out.reserve(coords.size() * 2);
    for (int i = 0; i + 1 < coords.size(); ++i) {
        const Coordinate& a = coords.at(i);
        const Coordinate& b = coords.at(i + 1);
        out.append(a);
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len = std::hypot(dx, dy);
        if (len > step && std::isfinite(len)) {
            int n = static_cast<int>(std::ceil(len / step));
            n = std::clamp(n, 1, 2048);
            for (int k = 1; k < n; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(n);
                out.append(Coordinate(a.x + dx * t, a.y + dy * t));
            }
        }
    }
    out.append(coords.last());
    return out;
}

QPainterPath buildLinePath(const QVector<Coordinate>& rawCoords, const VectorStyleRenderContext& ctx,
                           QVector<QPointF>* contiguousPoints = nullptr)
{
    const QVector<Coordinate> coords = densifyCoordinates(rawCoords, ctx);
    QPainterPath path;
    bool penDown = false;
    for (const Coordinate& c : coords) {
        bool ok = false;
        const QPointF p = projectOrInvalid(c, ctx, &ok);
        if (!ok) {
            penDown = false;
            continue;
        }
        if (!penDown) {
            path.moveTo(p);
            penDown = true;
            if (contiguousPoints) {
                if (!contiguousPoints->isEmpty()) {
                    contiguousPoints->append(QPointF(qQNaN(), qQNaN()));
                }
                contiguousPoints->append(p);
            }
        } else {
            path.lineTo(p);
            if (contiguousPoints) {
                contiguousPoints->append(p);
            }
        }
    }
    return path;
}

bool buildRingPolygon(const QVector<Coordinate>& rawRing, const VectorStyleRenderContext& ctx,
                      QPolygonF* out)
{
    const QVector<Coordinate> ring = densifyCoordinates(rawRing, ctx);
    out->clear();
    out->reserve(ring.size());
    for (const Coordinate& c : ring) {
        QPointF p;
        if (!projectCoord(c, ctx, &p)) {
            out->clear();
            return false;
        }
        out->append(p);
    }
    if (out->size() >= 2 && out->first() != out->last()) {
        out->append(out->first());
    }
    return out->size() >= 3;
}

QPainterPath buildPolygonPath(const QVector<QVector<Coordinate>>& rings,
                              const VectorStyleRenderContext& ctx)
{
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (const QVector<Coordinate>& ring : rings) {
        QPolygonF poly;
        if (buildRingPolygon(ring, ctx, &poly)) {
            path.addPolygon(poly);
            path.closeSubpath();
        }
    }
    return path;
}

QVector<Coordinate> circleRing(const geom::Circle& circle)
{
    const double r = std::abs(circle.radius());
    QVector<Coordinate> ring;
    if (!(r > 0.0) || !circle.center().isValid()) {
        return ring;
    }
    constexpr int kSegments = 96;
    ring.reserve(kSegments + 1);
    for (int i = 0; i <= kSegments; ++i) {
        const double a = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(kSegments);
        ring.append(Coordinate(circle.center().x + r * std::cos(a),
                               circle.center().y + r * std::sin(a)));
    }
    return ring;
}

// ---------------------------------------------------------------------------
// Point symbols
// ---------------------------------------------------------------------------

void drawCircleSymbol(QPainter& p, const style::CircleStyle& circle, const QPointF& pos)
{
    const double opacity = std::clamp(static_cast<double>(circle.opacity), 0.0, 1.0);
    const double radius = std::abs(static_cast<double>(circle.radius));
    if (opacity <= 0.0 || !(radius > 0.0)) {
        return;
    }
    const QPointF center = pos + circle.displacement;
    const QRectF rect(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0);
    p.save();
    p.setOpacity(p.opacity() * opacity);
    if (fillVisible(circle.fill)) {
        p.setPen(Qt::NoPen);
        p.setBrush(fillBrush(circle.fill));
        p.drawEllipse(rect);
    }
    QPen pen;
    if (makePen(circle.stroke, &pen)) {
        p.setBrush(Qt::NoBrush);
        p.setPen(pen);
        p.drawEllipse(rect);
    }
    p.restore();
}

void drawRegularShapeSymbol(QPainter& p, const style::RegularShapeStyle& shape, const QPointF& pos,
                            const VectorStyleRenderContext& ctx)
{
    const double opacity = std::clamp(static_cast<double>(shape.opacity), 0.0, 1.0);
    if (opacity <= 0.0) {
        return;
    }
    const QPointF center = pos + shape.displacement;
    const double extraRot = shape.rotateWithView ? ctx.viewRotation : 0.0;
    const QPolygonF poly = VectorStyleRenderer::regularShapePolygon(shape, center, extraRot);
    if (poly.isEmpty()) {
        return;
    }
    QPainterPath path;
    path.addPolygon(poly);
    path.closeSubpath();
    p.save();
    p.setOpacity(p.opacity() * opacity);
    drawPathWithStyle(p, path, shape.fill, shape.stroke);
    p.restore();
}

void drawIconSymbol(QPainter& p, const style::IconStyle& icon, const QPointF& pos,
                    const VectorStyleRenderContext& ctx)
{
    const QImage img = iconImageForStyle(icon);
    if (img.isNull()) {
        return;
    }
    const double opacity = std::clamp(static_cast<double>(icon.opacity), 0.0, 1.0);
    if (opacity <= 0.0) {
        return;
    }
    const double dpr = img.devicePixelRatio() > 0.0 ? img.devicePixelRatio() : 1.0;
    QSizeF logical = (icon.imgSize.width() > 0.0 && icon.imgSize.height() > 0.0)
        ? icon.imgSize
        : QSizeF(static_cast<double>(img.width()) / dpr,
                 static_cast<double>(img.height()) / dpr);
    const double scale = std::max(0.0, static_cast<double>(icon.scale));
    const QSizeF drawSize(logical.width() * scale, logical.height() * scale);
    if (!(drawSize.width() > 0.0) || !(drawSize.height() > 0.0)) {
        return;
    }

    double ax = icon.anchor.x();
    double ay = icon.anchor.y();
    if (icon.anchorXUnits == style::IconStyle::AnchorUnits::Fraction) {
        ax *= logical.width();
    }
    if (icon.anchorYUnits == style::IconStyle::AnchorUnits::Fraction) {
        ay *= logical.height();
    }
    ax *= scale;
    ay *= scale;

    const double rotDeg =
        (icon.rotation + (icon.rotateWithView ? ctx.viewRotation : 0.0)) * kRadToDeg;
    p.save();
    p.setOpacity(p.opacity() * opacity);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.translate(pos + icon.displacement);
    if (std::abs(rotDeg) > 1e-9) {
        p.rotate(rotDeg);
    }
    p.drawImage(QRectF(-ax, -ay, drawSize.width(), drawSize.height()), img);
    p.restore();
}

void drawPointSymbol(QPainter& p, const style::Style& style, const QPointF& pos,
                     const VectorStyleRenderContext& ctx)
{
    if (style.icon) {
        drawIconSymbol(p, *style.icon, pos, ctx);
        return;
    }
    if (style.regularShape) {
        drawRegularShapeSymbol(p, *style.regularShape, pos, ctx);
        return;
    }
    if (style.circle) {
        drawCircleSymbol(p, *style.circle, pos);
        return;
    }
    // 无显式点符号时退化为实心圆点，保证基础点要素可见。
    style::CircleStyle fallback;
    fallback.radius = 5.0f;
    if (style.fill) {
        fallback.fill = *style.fill;
    } else {
        fallback.fill.color = QColor(255, 120, 48, 230);
    }
    if (style.stroke) {
        fallback.stroke = *style.stroke;
    } else {
        fallback.stroke.color = QColor(255, 255, 255, 230);
        fallback.stroke.width = 1.0f;
    }
    drawCircleSymbol(p, fallback, pos);
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

void drawTextPath(QPainter& p, const QPainterPath& path, const QColor& glyphColor,
                  const std::optional<style::Stroke>& halo)
{
    QPen haloPen;
    if (halo && makePen(*halo, &haloPen)) {
        p.setBrush(Qt::NoBrush);
        p.strokePath(path, haloPen);
    }
    if (glyphColor.isValid() && glyphColor.alpha() > 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(QBrush(glyphColor));
        p.fillPath(path, QBrush(glyphColor));
    }
}

void drawBackgroundBox(QPainter& p, const style::TextStyle& t, const QRectF& textRect)
{
    const double padW = std::max(0.0, t.padding.width());
    const double padH = std::max(0.0, t.padding.height());
    const QRectF bg(textRect.left() - padW, textRect.top() - padH,
                    textRect.width() + padW * 2.0, textRect.height() + padH * 2.0);
    if (t.backgroundFill && fillVisible(*t.backgroundFill)) {
        p.setPen(Qt::NoPen);
        p.setBrush(fillBrush(*t.backgroundFill));
        p.drawRect(bg);
    }
    QPen pen;
    if (t.backgroundStroke && makePen(*t.backgroundStroke, &pen)) {
        p.setBrush(Qt::NoBrush);
        p.setPen(pen);
        p.drawRect(bg);
    }
}

void drawTextAtPoint(QPainter& p, const style::TextStyle& t, const QPointF& pos,
                     const VectorStyleRenderContext& ctx)
{
    const QString text = t.text;
    if (text.isEmpty()) {
        return;
    }
    const QFont font = textFont(t);
    const QFontMetricsF fm(font);
    const double textW = fm.horizontalAdvance(text);
    const double ascent = fm.ascent();
    const double descent = fm.descent();

    double textX = 0.0;
    switch (t.textAlign) {
    case style::TextAlign::Left:
    case style::TextAlign::Start:
        textX = 0.0;
        break;
    case style::TextAlign::Right:
    case style::TextAlign::End:
        textX = -textW;
        break;
    case style::TextAlign::Center:
    default:
        textX = -textW * 0.5;
        break;
    }

    double baselineY = 0.0;
    switch (t.textBaseline) {
    case style::TextBaseline::Top:
    case style::TextBaseline::Hanging:
        baselineY = ascent;
        break;
    case style::TextBaseline::Bottom:
    case style::TextBaseline::Ideographic:
        baselineY = -descent;
        break;
    case style::TextBaseline::Alphabetic:
        baselineY = 0.0;
        break;
    case style::TextBaseline::Middle:
    default:
        baselineY = (ascent - descent) * 0.5;
        break;
    }

    const QRectF textRect(textX, baselineY - ascent, textW, ascent + descent);
    const double rotDeg =
        (t.rotation + (t.rotateWithView ? ctx.viewRotation : 0.0)) * kRadToDeg;

    p.save();
    p.translate(pos + QPointF(t.offsetX, t.offsetY));
    if (std::abs(rotDeg) > 1e-9) {
        p.rotate(rotDeg);
    }
    if (t.backgroundFill || t.backgroundStroke) {
        drawBackgroundBox(p, t, textRect);
    }
    QPainterPath path;
    path.addText(QPointF(textX, baselineY), font, text);
    drawTextPath(p, path, textGlyphColor(t), t.stroke);
    p.restore();
}

void drawTextAlongPolyline(QPainter& p, const style::TextStyle& t, QVector<QPointF> points)
{
    const QString text = t.text;
    if (text.isEmpty() || points.size() < 2) {
        return;
    }
    // 若整条线主要向左延伸，则反向以便文字从左到右排布。
    if (points.last().x() < points.first().x()) {
        std::reverse(points.begin(), points.end());
    }

    QVector<double> segLen;
    segLen.reserve(points.size() - 1);
    double totalLen = 0.0;
    for (int i = 1; i < points.size(); ++i) {
        const QPointF d = points.at(i) - points.at(i - 1);
        const double len = std::hypot(d.x(), d.y());
        segLen.append(len);
        totalLen += len;
    }
    if (!(totalLen > 0.0)) {
        return;
    }

    const QFont font = textFont(t);
    const QFontMetricsF fm(font);
    const double textW = fm.horizontalAdvance(text);
    const double ascent = fm.ascent();
    const double descent = fm.descent();
    const QColor glyphColor = textGlyphColor(t);
    const double startDist = std::max(0.0, (totalLen - textW) * 0.5);

    auto pointAt = [&](double dist, QPointF* outPoint, double* outAngleDeg) -> bool {
        if (dist < 0.0 || dist > totalLen) {
            return false;
        }
        double acc = 0.0;
        for (int i = 0; i < segLen.size(); ++i) {
            const double len = segLen.at(i);
            if (len <= 1e-9) {
                continue;
            }
            if (dist <= acc + len + 1e-9) {
                const double u = std::clamp((dist - acc) / len, 0.0, 1.0);
                const QPointF a = points.at(i);
                const QPointF b = points.at(i + 1);
                *outPoint = a + (b - a) * u;
                *outAngleDeg = std::atan2(b.y() - a.y(), b.x() - a.x()) * kRadToDeg;
                return true;
            }
            acc += len;
        }
        return false;
    };

    double cursor = startDist;
    for (const QChar& ch : text) {
        const double adv = std::max(fm.horizontalAdvance(ch), 0.0);
        const double charDist = cursor + adv * 0.5;
        QPointF pt;
        double angleDeg = 0.0;
        if (pointAt(charDist, &pt, &angleDeg)) {
            QPainterPath path;
            path.addText(QPointF(-adv * 0.5, (ascent - descent) * 0.5 + t.offsetY), font,
                         QString(ch));
            p.save();
            p.translate(pt);
            if (std::abs(angleDeg) > 1e-9) {
                p.rotate(angleDeg);
            }
            drawTextPath(p, path, glyphColor, t.stroke);
            p.restore();
        }
        cursor += adv;
        if (cursor > totalLen) {
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// Feature geometry drawing
// ---------------------------------------------------------------------------

void paintPointGeometry(QPainter& p, const style::Style& style, const Coordinate& c,
                        const VectorStyleRenderContext& ctx)
{
    QPointF pt;
    if (!projectCoord(c, ctx, &pt)) {
        return;
    }
    drawPointSymbol(p, style, pt, ctx);
    if (style.text) {
        drawTextAtPoint(p, *style.text, pt, ctx);
    }
}

void paintLineGeometry(QPainter& p, const style::Style& style, const QVector<Coordinate>& coords,
                       const VectorStyleRenderContext& ctx)
{
    if (coords.size() < 2) {
        if (coords.size() == 1 && style.text) {
            paintPointGeometry(p, style, coords.first(), ctx);
        }
        return;
    }
    QVector<QPointF> projected;
    const QPainterPath linePath = buildLinePath(coords, ctx, &projected);
    QPen pen;
    if (style.stroke && makePen(*style.stroke, &pen)) {
        p.setBrush(Qt::NoBrush);
        p.setPen(pen);
        p.drawPath(linePath);
    }
    if (!style.text) {
        return;
    }
    if (style.text->placement == style::TextPlacement::LineString) {
        // 拆分为连续可见点段
        QVector<QPointF> segment;
        for (const QPointF& pt : projected) {
            if (std::isnan(pt.x()) || std::isnan(pt.y())) {
                if (segment.size() >= 2) {
                    drawTextAlongPolyline(p, *style.text, segment);
                }
                segment.clear();
            } else {
                segment.append(pt);
            }
        }
        if (segment.size() >= 2) {
            drawTextAlongPolyline(p, *style.text, segment);
        }
    } else {
        const Coordinate center = geom::LineString(coords).extent().center();
        QPointF pt;
        if (projectCoord(center, ctx, &pt)) {
            drawTextAtPoint(p, *style.text, pt, ctx);
        }
    }
}

void paintDrapedPolygonFill(QPainter& p, const style::Fill& fill,
                            const QVector<QVector<Coordinate>>& rings,
                            const VectorStyleRenderContext& ctx)
{
    if (rings.isEmpty() || rings.first().size() < 3 || !fillVisible(fill)) {
        return;
    }
    QVector<Coordinate> ring = rings.first();
    if (ring.size() >= 2 && ring.first().approximatelyEqual(ring.last(), 1e-12)) {
        ring.removeLast();
    }
    if (ring.size() < 3) {
        return;
    }
    if (geom::signedArea(ring) < 0.0) {
        std::reverse(ring.begin(), ring.end());
    }
    geom::Polygon poly(QVector<QVector<Coordinate>>{ring});
    const QVector<int> tris = poly.triangulate();
    if (tris.isEmpty()) {
        return;
    }

    struct DrapeVert {
        Coordinate c;
        double z = 0.0;
    };
    struct DrapeTri {
        DrapeVert v0;
        DrapeVert v1;
        DrapeVert v2;
        double maxEdge = 0.0;
        bool operator<(const DrapeTri& other) const { return maxEdge < other.maxEdge; }
    };
    auto edgeLen = [](const DrapeVert& a, const DrapeVert& b) { return a.c.distance2D(b.c); };
    auto finishTri = [&](DrapeTri& t) {
        t.maxEdge = std::max(edgeLen(t.v0, t.v1),
                             std::max(edgeLen(t.v1, t.v2), edgeLen(t.v2, t.v0)));
    };
    auto makeVert = [&](const Coordinate& c) {
        DrapeVert v;
        v.c = c;
        v.z = elevationZAt(c, ctx);
        return v;
    };

    QVector<DrapeVert> ringVerts;
    ringVerts.reserve(ring.size());
    for (const Coordinate& c : ring) {
        ringVerts.append(makeVert(c));
    }

    const Extent ext = poly.extent();
    const double area = std::max(1e-12, ext.width() * ext.height());
    constexpr int kMaxTriangles = 6000;
    const double baseStep = effDrapeStep(ctx);
    const double step = std::max(baseStep, std::sqrt(2.0 * area / kMaxTriangles));

    std::priority_queue<DrapeTri> queue;
    for (int i = 0; i + 2 < tris.size(); i += 3) {
        DrapeTri t;
        t.v0 = ringVerts.at(tris.at(i));
        t.v1 = ringVerts.at(tris.at(i + 1));
        t.v2 = ringVerts.at(tris.at(i + 2));
        finishTri(t);
        queue.push(t);
    }

    auto splitLongestEdge = [&](const DrapeTri& t) -> std::pair<DrapeTri, DrapeTri> {
        const double ab = edgeLen(t.v0, t.v1);
        const double bc = edgeLen(t.v1, t.v2);
        const double ca = edgeLen(t.v2, t.v0);
        auto midVert = [&](const DrapeVert& a, const DrapeVert& b) {
            return makeVert(Coordinate((a.c.x + b.c.x) * 0.5, (a.c.y + b.c.y) * 0.5));
        };
        DrapeTri t1;
        DrapeTri t2;
        if (ab >= bc && ab >= ca) {
            const DrapeVert m = midVert(t.v0, t.v1);
            t1 = DrapeTri{t.v0, m, t.v2, 0.0};
            t2 = DrapeTri{m, t.v1, t.v2, 0.0};
        } else if (bc >= ca) {
            const DrapeVert m = midVert(t.v1, t.v2);
            t1 = DrapeTri{t.v0, t.v1, m, 0.0};
            t2 = DrapeTri{t.v0, m, t.v2, 0.0};
        } else {
            const DrapeVert m = midVert(t.v2, t.v0);
            t1 = DrapeTri{t.v0, t.v1, m, 0.0};
            t2 = DrapeTri{t.v1, t.v2, m, 0.0};
        }
        finishTri(t1);
        finishTri(t2);
        return {t1, t2};
    };

    // 自适应最长边细分：全局优先细分最长边，保证所有区域均匀细化且不会因预算耗尽出现空洞。
    while (!queue.empty() && static_cast<int>(queue.size()) < kMaxTriangles) {
        const DrapeTri top = queue.top();
        if (top.maxEdge <= step) {
            break;
        }
        queue.pop();
        const auto children = splitLongestEdge(top);
        queue.push(children.first);
        queue.push(children.second);
    }

    QPainterPath meshPath;
    meshPath.setFillRule(Qt::WindingFill);
    auto appendProjected = [&](const DrapeVert& a, const DrapeVert& b, const DrapeVert& c) {
        QPointF pa;
        QPointF pb;
        QPointF pc;
        auto projectVert = [&](const DrapeVert& v, QPointF* out) {
            Coordinate shifted = v.c;
            if (ctx.worldOffsetX != 0.0) {
                shifted.x += ctx.worldOffsetX;
            }
            return VectorStyleRenderer::projectPoint(shifted, ctx.origin, ctx.mvp, ctx.viewport,
                                                     out, v.z);
        };
        if (!projectVert(a, &pa) || !projectVert(b, &pb) || !projectVert(c, &pc)) {
            return;
        }
        // 世界空间 CCW 的朝上三角面投影到屏幕（y 向下）后应为顺时针（负面积）。
        // 剔除背向相机的陡坡三角面，避免正反绕向在 WindingFill 下相互抵消。
        const double cross =
            (pb.x() - pa.x()) * (pc.y() - pa.y()) - (pb.y() - pa.y()) * (pc.x() - pa.x());
        if (cross >= -1e-9) {
            return;
        }
        meshPath.moveTo(pa);
        meshPath.lineTo(pb);
        meshPath.lineTo(pc);
        meshPath.closeSubpath();
    };
    while (!queue.empty()) {
        const DrapeTri t = queue.top();
        queue.pop();
        appendProjected(t.v0, t.v1, t.v2);
    }
    if (meshPath.isEmpty()) {
        return;
    }

    QPainterPath holeClip;
    if (rings.size() > 1) {
        // 仅对洞做屏幕空间裁切；外轮廓由贴地三角网自身投影形成，随地形起伏。
        holeClip.addRect(QRectF(0.0, 0.0, static_cast<double>(ctx.viewport.width()),
                                static_cast<double>(ctx.viewport.height())));
        QPainterPath holesPath;
        holesPath.setFillRule(Qt::OddEvenFill);
        for (int i = 1; i < rings.size(); ++i) {
            QPolygonF poly;
            if (buildRingPolygon(rings.at(i), ctx, &poly)) {
                holesPath.addPolygon(poly);
                holesPath.closeSubpath();
            }
        }
        if (!holesPath.isEmpty()) {
            holeClip = holeClip.subtracted(holesPath);
        }
    }
    const QBrush brush = fillBrush(fill);
    p.save();
    if (!holeClip.isEmpty()) {
        p.setClipPath(holeClip, Qt::IntersectClip);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(brush);
    if (meshPath.elementCount() > 512) {
        // 高密度贴地网格在开启抗锯齿时 Qt 路径光栅化开销极高；关闭填充抗锯齿，
        // 外轮廓仍由带抗锯齿的描边覆盖。
        p.setRenderHint(QPainter::Antialiasing, false);
    }
    p.fillPath(meshPath, brush);
    p.restore();
}

void paintPolygonGeometry(QPainter& p, const style::Style& style,
                          const QVector<QVector<Coordinate>>& rings,
                          const Coordinate& labelAnchor, const VectorStyleRenderContext& ctx)
{
    const QPainterPath path = buildPolygonPath(rings, ctx);
    if (!path.isEmpty()) {
        if (style.fill && fillVisible(*style.fill)) {
            if (ctx.elevationSampler) {
                paintDrapedPolygonFill(p, *style.fill, rings, ctx);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(fillBrush(*style.fill));
                p.drawPath(path);
            }
        }
        QPen pen;
        if (style.stroke && makePen(*style.stroke, &pen)) {
            p.setBrush(Qt::NoBrush);
            p.setPen(pen);
            p.drawPath(path);
        }
    }
    if (style.text) {
        QPointF pt;
        if (projectCoord(labelAnchor, ctx, &pt)) {
            drawTextAtPoint(p, *style.text, pt, ctx);
        }
    }
}

} // namespace

bool VectorStyleRenderer::projectPoint(const Coordinate& coord, const Coordinate& origin,
                                       const QMatrix4x4& mvp, const QSize& viewport, QPointF* out,
                                       double z)
{
    if (!coord.isFinite() || viewport.width() <= 0 || viewport.height() <= 0) {
        return false;
    }
    const float lx = static_cast<float>(coord.x - origin.x);
    const float ly = static_cast<float>(coord.y - origin.y);
    const float lz = static_cast<float>(std::isfinite(z) ? z : 0.0);
    const QVector4D clip = mvp * QVector4D(lx, ly, lz, 1.0f);
    if (!(clip.w() > 1e-6f) || !std::isfinite(clip.w())) {
        return false;
    }
    const float ndcX = clip.x() / clip.w();
    const float ndcY = clip.y() / clip.w();
    const float ndcZ = clip.z() / clip.w();
    if (!std::isfinite(ndcX) || !std::isfinite(ndcY) || !std::isfinite(ndcZ)) {
        return false;
    }
    if (ndcZ < -1.01f || ndcZ > 1.01f) {
        return false;
    }
    const double sx = (static_cast<double>(ndcX) * 0.5 + 0.5) * viewport.width();
    const double sy = (1.0 - (static_cast<double>(ndcY) * 0.5 + 0.5)) * viewport.height();
    if (out) {
        *out = QPointF(sx, sy);
    }
    return true;
}

QPolygonF VectorStyleRenderer::regularShapePolygon(const style::RegularShapeStyle& shape,
                                                   const QPointF& center,
                                                   double extraRotationRad)
{
    const double r = std::max(0.0, static_cast<double>(shape.radius) * shape.scale);
    if (!(r > 0.0)) {
        return QPolygonF();
    }
    QVector<QPointF> pts;

    auto addPolar = [&pts](double radius, double theta) {
        pts.append(QPointF(radius * std::cos(theta), radius * std::sin(theta)));
    };
    auto addCircle = [&pts, r]() {
        constexpr int kN = 64;
        for (int i = 0; i < kN; ++i) {
            const double a = 2.0 * kPi * static_cast<double>(i) / kN;
            pts.append(QPointF(r * std::cos(a), r * std::sin(a)));
        }
    };
    auto addCross = [&pts, r]() {
        const double t = std::max(1.0, r * 0.32);
        pts << QPointF(-t, -r) << QPointF(t, -r) << QPointF(t, -t) << QPointF(r, -t)
            << QPointF(r, t) << QPointF(t, t) << QPointF(t, r) << QPointF(-t, r)
            << QPointF(-t, t) << QPointF(-r, t) << QPointF(-r, -t) << QPointF(-t, -t);
    };

    switch (shape.shape) {
    case style::RegularShapeType::Circle:
        addCircle();
        break;
    case style::RegularShapeType::Square:
        pts << QPointF(-r, -r) << QPointF(r, -r) << QPointF(r, r) << QPointF(-r, r);
        break;
    case style::RegularShapeType::Triangle:
        for (int i = 0; i < 3; ++i) {
            addPolar(r, -kPi * 0.5 + i * (2.0 * kPi / 3.0));
        }
        break;
    case style::RegularShapeType::Diamond:
        pts << QPointF(0.0, -r) << QPointF(r, 0.0) << QPointF(0.0, r) << QPointF(-r, 0.0);
        break;
    case style::RegularShapeType::Pentagon:
        for (int i = 0; i < 5; ++i) {
            addPolar(r, -kPi * 0.5 + i * (2.0 * kPi / 5.0));
        }
        break;
    case style::RegularShapeType::Hexagon:
        for (int i = 0; i < 6; ++i) {
            addPolar(r, -kPi * 0.5 + i * (2.0 * kPi / 6.0));
        }
        break;
    case style::RegularShapeType::Star: {
        const double r2 = shape.radius2 > 0.0f
            ? static_cast<double>(shape.radius2) * shape.scale
            : r * 0.42;
        for (int i = 0; i < 10; ++i) {
            const bool inner = (i % 2 == 1);
            addPolar(inner ? r2 : r, -kPi * 0.5 + i * (kPi / 5.0));
        }
        break;
    }
    case style::RegularShapeType::Cross:
    case style::RegularShapeType::Plus:
        addCross();
        break;
    case style::RegularShapeType::X: {
        const double t = std::max(1.0, r * 0.32);
        const double s = std::sqrt(0.5);
        QVector<QPointF> cross;
        cross << QPointF(-t, -r) << QPointF(t, -r) << QPointF(t, -t) << QPointF(r, -t)
              << QPointF(r, t) << QPointF(t, t) << QPointF(t, r) << QPointF(-t, r)
              << QPointF(-t, t) << QPointF(-r, t) << QPointF(-r, -t) << QPointF(-t, -t);
        for (const QPointF& q : cross) {
            // 旋转 45°：x' = (x - y) * s, y' = (x + y) * s
            pts.append(QPointF((q.x() - q.y()) * s, (q.x() + q.y()) * s));
        }
        break;
    }
    case style::RegularShapeType::Polygon:
    default: {
        const int n = shape.points;
        const double r2 = shape.radius2 > 0.0f
            ? static_cast<double>(shape.radius2) * shape.scale
            : 0.0;
        if (n < 3) {
            addCircle();
        } else {
            for (int i = 0; i < n; ++i) {
                const double radius = (r2 > 0.0 && (i % 2 == 1)) ? r2 : r;
                addPolar(radius, -kPi * 0.5 + shape.angle + i * (2.0 * kPi / n));
            }
        }
        break;
    }
    }

    const double rot = shape.rotation + extraRotationRad
        + (shape.shape == style::RegularShapeType::Polygon ? 0.0 : shape.angle);
    QPolygonF poly;
    poly.reserve(pts.size());
    for (const QPointF& pt : pts) {
        const QPointF rp = rotatePoint(pt, rot);
        poly.append(center + rp);
    }
    return poly;
}

bool VectorStyleRenderer::loadIconImage(const style::IconStyle& icon, QImage* out)
{
    const QImage img = iconImageForStyle(icon);
    if (img.isNull()) {
        return false;
    }
    if (out) {
        *out = img;
    }
    return true;
}

void VectorStyleRenderer::clearImageCache()
{
    iconImageCache().clear();
}

int VectorStyleRenderer::cachedImageCount()
{
    return iconImageCache().size();
}

void VectorStyleRenderer::paintGeometry(QPainter& painter, const style::Style& style,
                                        const geom::Geometry& geometry,
                                        const VectorStyleRenderContext& ctx,
                                        const Feature* feature)
{
    Q_UNUSED(feature);
    if (geometry.isEmpty()) {
        return;
    }
    switch (geometry.type()) {
    case GeometryType::Point: {
        const auto& pt = static_cast<const geom::Point&>(geometry);
        if (!pt.isEmpty()) {
            paintPointGeometry(painter, style, pt.coordinate(), ctx);
        }
        break;
    }
    case GeometryType::MultiPoint: {
        const auto& mp = static_cast<const geom::MultiPoint&>(geometry);
        for (const Coordinate& c : mp.coordinates()) {
            paintPointGeometry(painter, style, c, ctx);
        }
        break;
    }
    case GeometryType::LineString: {
        const auto& ls = static_cast<const geom::LineString&>(geometry);
        paintLineGeometry(painter, style, ls.coordinates(), ctx);
        break;
    }
    case GeometryType::MultiLineString: {
        const auto& mls = static_cast<const geom::MultiLineString&>(geometry);
        for (const auto& line : mls.lines()) {
            paintLineGeometry(painter, style, line, ctx);
        }
        break;
    }
    case GeometryType::Polygon: {
        const auto& poly = static_cast<const geom::Polygon&>(geometry);
        paintPolygonGeometry(painter, style, poly.rings(), poly.extent().center(), ctx);
        break;
    }
    case GeometryType::MultiPolygon: {
        const auto& mp = static_cast<const geom::MultiPolygon&>(geometry);
        const Coordinate labelAnchor = mp.extent().center();
        for (const auto& rings : mp.polygons()) {
            paintPolygonGeometry(painter, style, rings, labelAnchor, ctx);
        }
        break;
    }
    case GeometryType::Circle: {
        const auto& circle = static_cast<const geom::Circle&>(geometry);
        const QVector<Coordinate> ring = circleRing(circle);
        if (!ring.isEmpty()) {
            paintPolygonGeometry(painter, style, QVector<QVector<Coordinate>>{ring},
                                 circle.center(), ctx);
        } else if (style.text) {
            QPointF pt;
            if (projectCoord(circle.center(), ctx, &pt)) {
                drawTextAtPoint(painter, *style.text, pt, ctx);
            }
        }
        break;
    }
    case GeometryType::GeometryCollection: {
        const auto& gc = static_cast<const geom::GeometryCollection&>(geometry);
        for (const auto& child : gc.geometries()) {
            if (child) {
                paintGeometry(painter, style, *child, ctx, feature);
            }
        }
        break;
    }
    default:
        break;
    }
}

void VectorStyleRenderer::paint(QPainter& painter, const Map& map, const MapCamera& camera)
{
    paint(painter, map, camera, ElevationSampler());
}

void VectorStyleRenderer::paint(QPainter& painter, const Map& map, const MapCamera& camera,
                                ElevationSampler elevationSampler)
{
    const View* view = map.view();
    if (!view || view->mode() == ViewMode::Mode3D) {
        return;
    }
    const QSize viewport = camera.viewportSize();
    if (viewport.width() <= 0 || viewport.height() <= 0) {
        return;
    }

    struct LayerEntry {
        layer::VectorLayer* layer = nullptr;
        double opacity = 1.0;
    };
    QVector<LayerEntry> entries;

    std::function<void(layer::BaseLayer*, double, bool)> collect =
        [&](layer::BaseLayer* l, double parentOpacity, bool parentVisible) {
            if (!l || !l->visible() || !parentVisible) {
                return;
            }
            const double opacity = parentOpacity * std::clamp(l->opacity(), 0.0, 1.0);
            if (l->layerType() == LayerType::LayerGroup) {
                auto* group = dynamic_cast<layer::LayerGroup*>(l);
                if (!group) {
                    return;
                }
                for (const auto& child : group->layers()) {
                    collect(child.get(), opacity, true);
                }
            } else if (auto* vl = dynamic_cast<layer::VectorLayer*>(l)) {
                entries.append(LayerEntry{vl, opacity});
            }
        };
    for (const auto& layer : map.layers()) {
        collect(layer.get(), 1.0, true);
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const LayerEntry& a, const LayerEntry& b) {
                         return a.layer->zIndex() < b.layer->zIndex();
                     });

    VectorStyleRenderContext ctx;
    ctx.mvp = camera.viewProjection();
    ctx.origin = camera.origin();
    ctx.viewport = viewport;
    ctx.resolution = view->resolution();
    ctx.viewRotation = view->rotation();
    ctx.elevationSampler = std::move(elevationSampler);
    if (ctx.elevationSampler) {
        ctx.drapeStep = std::max(1e-9, ctx.resolution * 8.0);
    }

    // 世界循环：当视图横向范围超出投影世界范围（例如缩小到全球视图）时，
    // 在相邻世界副本的偏移处重复绘制矢量要素。
    QVector<double> worldOffsets;
    worldOffsets.append(0.0);
    {
        const proj::Projection viewProjInfo =
            proj::ProjectionRegistry::instance().get(view->projectionCode());
        const Extent projExtent = viewProjInfo.extent();
        if (viewProjInfo.canWrapX() && projExtent.isValid() && projExtent.width() > 0.0) {
            Extent visExt = view->calculateExtent(viewport.width(), viewport.height());
            if (view->pitch() > 1.0) {
                const double sampleX[] = {0.0, static_cast<double>(viewport.width()) * 0.5,
                                          static_cast<double>(viewport.width())};
                const double sampleY[] = {static_cast<double>(viewport.height()) * 0.2,
                                          static_cast<double>(viewport.height()) * 0.5,
                                          static_cast<double>(viewport.height())};
                for (double sx : sampleX) {
                    for (double sy : sampleY) {
                        bool ok = false;
                        const Coordinate g = camera.screenToGround(sx, sy, 0.0, &ok);
                        if (ok && g.isFinite()) {
                            visExt.expand(g);
                        }
                    }
                }
            }
            if (visExt.isValid()) {
                const double span = projExtent.width();
                int kMin = static_cast<int>(
                    std::ceil((visExt.minX - projExtent.maxX) / span - 1e-9));
                int kMax = static_cast<int>(
                    std::floor((visExt.maxX - projExtent.minX) / span + 1e-9));
                kMin = std::max(kMin, -32);
                kMax = std::min(kMax, 32);
                if (kMax >= kMin && (kMin != 0 || kMax != 0)) {
                    worldOffsets.clear();
                    worldOffsets.reserve(kMax - kMin + 1);
                    for (int k = kMin; k <= kMax; ++k) {
                        worldOffsets.append(static_cast<double>(k) * span);
                    }
                }
            }
        }
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const double zoom = view->zoom();
    const double resolution = std::max(1e-12, view->resolution());

    for (const LayerEntry& entry : entries) {
        layer::VectorLayer* vl = entry.layer;
        if (!vl || !vl->source() || entry.opacity <= 0.0) {
            continue;
        }
        if (zoom < vl->minZoom() || zoom > vl->maxZoom()) {
            continue;
        }
        for (const auto& feature : vl->source()->features()) {
            if (!feature || !feature->geometry() || feature->geometry()->isEmpty()) {
                continue;
            }
            style::StyleList styles = vl->resolveStyles(*feature, resolution);
            if (styles.isEmpty()) {
                continue;
            }
            if (styles.size() > 1) {
                std::stable_sort(styles.begin(), styles.end(),
                                 [](const style::Style& a, const style::Style& b) {
                                     return a.zIndex < b.zIndex;
                                 });
            }
            for (const style::Style& st : styles) {
                for (double offsetX : worldOffsets) {
                    painter.save();
                    painter.setOpacity(painter.opacity() * entry.opacity);
                    ctx.worldOffsetX = offsetX;
                    paintGeometry(painter, st, *feature->geometry(), ctx, feature.get());
                    painter.restore();
                }
            }
            ctx.worldOffsetX = 0.0;
        }
    }
    painter.restore();
}

} // namespace render
} // namespace maplite
