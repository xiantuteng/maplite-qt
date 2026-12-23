#include "maplite/render/VectorStyleRenderer.h"

#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/VectorTileSource.h"
#include "maplite/style/MapboxStyle.h"
#include "maplite/core/TileGrid.h"
#include "maplite/source/TileCoord.h"

#include <QBrush>
#include <QByteArray>
#include <QColor>
#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QPainterPath>
#include <QPen>
#include <QUrl>
#include <QTransform>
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
    if (fill.gradientStops.size() >= 2) {
        QGradientStops stops;
        for (const style::GradientStop& gs : fill.gradientStops) {
            stops.append(qMakePair(std::clamp(gs.offset, 0.0, 1.0), gs.color));
        }
        if (fill.gradientType == style::Fill::GradientType::Radial) {
            QRadialGradient g(fill.gradientStart, 0.5, fill.gradientStart);
            g.setCoordinateMode(QGradient::ObjectBoundingMode);
            g.setStops(stops);
            return QBrush(g);
        }
        QLinearGradient g(fill.gradientStart, fill.gradientEnd);
        g.setCoordinateMode(QGradient::ObjectBoundingMode);
        g.setStops(stops);
        return QBrush(g);
    }
    if (!fill.pattern.isNull()) {
        return QBrush(fill.pattern);
    }
    return QBrush(fill.color);
}

bool fillVisible(const style::Fill& fill)
{
    if (fill.gradientStops.size() >= 2) {
        return true;
    }
    if (!fill.pattern.isNull()) {
        return true;
    }
    return fill.color.isValid() && fill.color.alpha() > 0;
}

QImage tintImage(const QImage& source, const QColor& color);

QImage applyIconEffects(const QImage& source, const style::IconStyle& icon)
{
    QImage img = source;
    if (!icon.crop.isEmpty()) {
        const QRectF c = icon.crop.normalized();
        const QRect fullRect(0, 0, img.width(), img.height());
        QRect cropRect(static_cast<int>(std::lround(c.x() * img.width())),
                       static_cast<int>(std::lround(c.y() * img.height())),
                       static_cast<int>(std::lround(c.width() * img.width())),
                       static_cast<int>(std::lround(c.height() * img.height())));
        cropRect = cropRect.intersected(fullRect);
        if (!cropRect.isEmpty()) {
            img = img.copy(cropRect);
        }
    }
    const bool hasColor = icon.color.isValid();
    const bool hasEffect = icon.invert || icon.grayscale
        || std::abs(icon.brightness) > 1e-6f || std::abs(icon.contrast) > 1e-6f;
    if (!hasColor && !hasEffect) {
        return img;
    }
    if (hasColor) {
        img = tintImage(img, icon.color);
    }
    if (!hasEffect) {
        return img;
    }
    img = img.convertToFormat(QImage::Format_ARGB32);
    const double contrast = 1.0 + static_cast<double>(icon.contrast);
    const double brightness = static_cast<double>(icon.brightness) * 255.0;
    for (int y = 0; y < img.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const QRgb p = line[x];
            double r = qRed(p), g = qGreen(p), b = qBlue(p);
            if (icon.grayscale) {
                const double yv = 0.299 * r + 0.587 * g + 0.114 * b;
                r = g = b = yv;
            }
            if (icon.invert) {
                r = 255.0 - r;
                g = 255.0 - g;
                b = 255.0 - b;
            }
            if (std::abs(icon.contrast) > 1e-6f) {
                r = (r - 128.0) * contrast + 128.0;
                g = (g - 128.0) * contrast + 128.0;
                b = (b - 128.0) * contrast + 128.0;
            }
            if (std::abs(icon.brightness) > 1e-6f) {
                r += brightness;
                g += brightness;
                b += brightness;
            }
            line[x] = qRgba(static_cast<int>(std::clamp(r, 0.0, 255.0)),
                            static_cast<int>(std::clamp(g, 0.0, 255.0)),
                            static_cast<int>(std::clamp(b, 0.0, 255.0)), qAlpha(p));
        }
    }
    return img;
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
    img = applyIconEffects(img, icon);
    if (cache.size() >= 256) {
        cache.clear();
    }
    cache.insert(cacheKey, img);
    return img;
}

QImage iconImageForStyle(const style::IconStyle& icon)
{
    const bool hasEffect = icon.invert || icon.grayscale
        || std::abs(icon.brightness) > 1e-6f || std::abs(icon.contrast) > 1e-6f
        || !icon.crop.isEmpty();
    if (icon.image.isNull() && icon.src.trimmed().isEmpty()) {
        return QImage();
    }
    if (icon.image.isNull() || icon.color.isValid() || hasEffect) {
        QString key;
        if (icon.image.isNull()) {
            key = QStringLiteral("src:") + icon.src;
        } else {
            key = QStringLiteral("mem:%1").arg(icon.image.cacheKey());
        }
        key += QLatin1Char('|') + (icon.color.isValid() ? QString::number(icon.color.rgba(), 16)
                                                        : QStringLiteral("-"));
        if (hasEffect) {
            key += QStringLiteral("|e:%1:%2:%3:%4:%5:%6:%7:%8:%9:%10")
                       .arg(icon.invert ? 1 : 0).arg(icon.grayscale ? 1 : 0)
                       .arg(static_cast<double>(icon.brightness), 0, 'f', 4)
                       .arg(static_cast<double>(icon.contrast), 0, 'f', 4)
                       .arg(icon.crop.x(), 0, 'f', 4).arg(icon.crop.y(), 0, 'f', 4)
                       .arg(icon.crop.width(), 0, 'f', 4).arg(icon.crop.height(), 0, 'f', 4)
                       .arg(icon.image.isNull() ? 1 : 0).arg(icon.image.cacheKey());
        }
        return resolveIconImage(icon, icon.image, key);
    }
    // Pass-through path for uncached direct QImage with no effects/color.
    return icon.image;
}

// ---------------------------------------------------------------------------
// Geometry projection helpers
// ---------------------------------------------------------------------------

bool projectCoord(const Coordinate& c, const VectorStyleRenderContext& ctx, QPointF* out)
{
    double z = 0.0;
    if (ctx.elevationSampler) {
        double sampled = 0.0;
        if (ctx.elevationSampler(c, &sampled) && std::isfinite(sampled)) {
            z = sampled;
        }
    }
    Coordinate shifted = c;
    if (ctx.worldOffsetX != 0.0) {
        shifted.x += ctx.worldOffsetX;
    }
    return VectorStyleRenderer::projectPoint(shifted, ctx.origin, ctx.mvp, ctx.viewport, out, z);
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

QPainterPath buildLinePath(const QVector<Coordinate>& coords, const VectorStyleRenderContext& ctx,
                           QVector<QPointF>* contiguousPoints = nullptr)
{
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

bool buildRingPolygon(const QVector<Coordinate>& ring, const VectorStyleRenderContext& ctx,
                      QPolygonF* out)
{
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

void applyLayerClip(QPainter& painter, const layer::BaseLayer* layer,
                    const VectorStyleRenderContext& ctx)
{
    if (!layer) return;
    const QRectF vc = layer->viewportClip();
    if (!vc.isEmpty() && ctx.viewport.width() > 0 && ctx.viewport.height() > 0) {
        const QRectF px(vc.x() * ctx.viewport.width(), vc.y() * ctx.viewport.height(),
                        vc.width() * ctx.viewport.width(), vc.height() * ctx.viewport.height());
        painter.setClipRect(px, Qt::IntersectClip);
    }
    if (layer->extentLimit().isValid()) {
        const Extent lim = layer->extentLimit();
        const Coordinate corners[4] = {
            Coordinate(lim.minX, lim.maxY), Coordinate(lim.maxX, lim.maxY),
            Coordinate(lim.maxX, lim.minY), Coordinate(lim.minX, lim.minY)};
        QPolygonF poly;
        bool ok = true;
        for (const Coordinate& c : corners) {
            QPointF pt;
            if (!projectCoord(c, ctx, &pt)) { ok = false; break; }
            poly.append(pt);
        }
        if (ok && poly.size() == 4) {
            QPainterPath limitPath;
            limitPath.addPolygon(poly);
            limitPath.closeSubpath();
            painter.setClipPath(limitPath, Qt::IntersectClip);
        }
    }
    const std::shared_ptr<geom::Geometry>& clip = layer->clipGeometry();
    if (!clip) return;
    QPainterPath clipPath;
    clipPath.setFillRule(Qt::OddEvenFill);
    auto addRings = [&](const QVector<QVector<Coordinate>>& rings) {
        for (const auto& ring : rings) {
            QPolygonF poly;
            for (const Coordinate& c : ring) {
                QPointF pt;
                if (projectCoord(c, ctx, &pt)) poly.append(pt);
            }
            if (poly.size() >= 3) {
                clipPath.addPolygon(poly);
                clipPath.closeSubpath();
            }
        }
    };
    if (const auto* poly = dynamic_cast<const geom::Polygon*>(clip.get())) {
        addRings(poly->rings());
    } else if (const auto* mp = dynamic_cast<const geom::MultiPolygon*>(clip.get())) {
        for (const auto& p : mp->polygons()) addRings(p);
    } else {
        return;
    }
    if (!clipPath.isEmpty()) {
        painter.setClipPath(clipPath, Qt::IntersectClip);
    }
}

QPainterPath buildCirclePath(const geom::Circle& circle, const VectorStyleRenderContext& ctx)
{
    const double r = std::abs(circle.radius());
    if (!(r > 0.0) || !circle.center().isValid()) {
        return QPainterPath();
    }
    constexpr int kSegments = 96;
    QVector<Coordinate> ring;
    ring.reserve(kSegments + 1);
    for (int i = 0; i <= kSegments; ++i) {
        const double a = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(kSegments);
        ring.append(Coordinate(circle.center().x + r * std::cos(a),
                               circle.center().y + r * std::sin(a)));
    }
    return buildPolygonPath(QVector<QVector<Coordinate>>{ring}, ctx);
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

void paintPolygonGeometry(QPainter& p, const style::Style& style,
                          const QVector<QVector<Coordinate>>& rings,
                          const Coordinate& labelAnchor, const VectorStyleRenderContext& ctx)
{
    const QPainterPath path = buildPolygonPath(rings, ctx);
    if (!path.isEmpty()) {
        drawPathWithStyle(p, path, style.fill, style.stroke);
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
        const QPainterPath path = buildCirclePath(circle, ctx);
        if (!path.isEmpty()) {
            drawPathWithStyle(painter, path, style.fill, style.stroke);
        }
        if (style.text) {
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

struct VectorLayerEntry {
    layer::BaseLayer* layer = nullptr;
    layer::VectorLayer* vector = nullptr;
    layer::VectorTileLayer* vectorTile = nullptr;
    double opacity = 1.0;
};

QVector<VectorLayerEntry> collectVisibleVectorLayers(const Map& map)
{
    QVector<VectorLayerEntry> entries;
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
                entries.append(VectorLayerEntry{l, vl, nullptr, opacity});
            } else if (auto* vtl = dynamic_cast<layer::VectorTileLayer*>(l)) {
                entries.append(VectorLayerEntry{l, nullptr, vtl, opacity});
            }
        };
    for (const auto& layer : map.layers()) {
        collect(layer.get(), 1.0, true);
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const VectorLayerEntry& a, const VectorLayerEntry& b) {
                         return a.layer->zIndex() < b.layer->zIndex();
                     });
    return entries;
}

QVector<double> computeWorldOffsets(const Map& map, const MapCamera& camera, const QSize& viewport)
{
    QVector<double> offsets;
    offsets.append(0.0);
    const View* view = map.view();
    if (!view) {
        return offsets;
    }
    const proj::Projection viewProjInfo =
        proj::ProjectionRegistry::instance().get(view->projectionCode());
    const Extent projExtent = viewProjInfo.extent();
    if (!viewProjInfo.canWrapX() || !projExtent.isValid() || !(projExtent.width() > 0.0)) {
        return offsets;
    }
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
    if (!visExt.isValid()) {
        return offsets;
    }
    const double span = projExtent.width();
    int kMin = static_cast<int>(std::ceil((visExt.minX - projExtent.maxX) / span - 1e-9));
    int kMax = static_cast<int>(std::floor((visExt.maxX - projExtent.minX) / span + 1e-9));
    kMin = std::max(kMin, -32);
    kMax = std::min(kMax, 32);
    if (kMax >= kMin && (kMin != 0 || kMax != 0)) {
        offsets.clear();
        offsets.reserve(kMax - kMin + 1);
        for (int k = kMin; k <= kMax; ++k) {
            offsets.append(static_cast<double>(k) * span);
        }
    }
    return offsets;
}

void VectorStyleRenderer::paint(QPainter& painter, const Map& map, const MapCamera& camera)
{
    const View* view = map.view();
    if (!view || view->mode() == ViewMode::Mode3D) {
        return;
    }
    const QSize viewport = camera.viewportSize();
    if (viewport.width() <= 0 || viewport.height() <= 0) {
        return;
    }

    const QVector<VectorLayerEntry> entries = collectVisibleVectorLayers(map);

    VectorStyleRenderContext ctx;
    ctx.mvp = camera.viewProjection();
    ctx.origin = camera.origin();
    ctx.viewport = viewport;
    ctx.resolution = view->resolution();
    ctx.viewRotation = view->rotation();

    // 世界循环：当视图横向范围超出投影世界范围（例如缩小到全球视图）时，
    // 在相邻世界副本的偏移处重复绘制矢量要素。
    const QVector<double> worldOffsets = computeWorldOffsets(map, camera, viewport);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const double zoom = view->zoom();
    const double resolution = std::max(1e-12, view->resolution());

    for (const VectorLayerEntry& entry : entries) {
        if (entry.vectorTile) {
            layer::VectorTileLayer* vtl = entry.vectorTile;
            source::VectorTileSource* src = vtl ? vtl->source() : nullptr;
            if (!vtl || !src || entry.opacity <= 0.0
                || zoom < vtl->minZoom() || zoom > vtl->maxZoom()) {
                continue;
            }
            const QString srcProj = src->projectionCode().isEmpty()
                ? QStringLiteral("EPSG:3857") : src->projectionCode();
            const TileGrid grid = src->effectiveTileGrid();
            int z = grid.zoomForResolution(resolution);
            z = std::clamp(z, grid.minZoom(), std::min(grid.maxZoom(), 20));
            Extent ext = view->calculateExtent(viewport.width(), viewport.height());
            if (srcProj.compare(view->projectionCode(), Qt::CaseInsensitive) != 0) {
                ext = proj::transformExtent(ext, view->projectionCode(), srcProj);
            }
            if (!ext.isValid()) {
                continue;
            }
            // 增大可见范围以覆盖旋转/倾斜视图，同时限制最大瓦片数。
            const double cx = ext.center().x;
            const double cy = ext.center().y;
            const double halfSpan = 1.6 * std::max(ext.width(), ext.height()) * 0.5;
            ext = Extent(cx - halfSpan, cy - halfSpan, cx + halfSpan, cy + halfSpan);
            const Extent gridExt = grid.extent().isValid() ? grid.extent() : Extent::world3857();
            Extent clampedExt = ext;
            if (srcProj.compare(QStringLiteral("EPSG:4326"), Qt::CaseInsensitive) == 0) {
                clampedExt.minY = std::max(clampedExt.minY, -89.9);
                clampedExt.maxY = std::min(clampedExt.maxY, 89.9);
            }
            int minX = 0, maxX = -1, minY = 0, maxY = -1;
            grid.tileRangeForExtent(clampedExt, z, minX, maxX, minY, maxY);
            const Coordinate srcCenter = proj::transform(view->center(), view->projectionCode(), srcProj);
            const double tileSpan = static_cast<double>(grid.tileSize()) * grid.resolution(z);
            const double centerTileX = tileSpan > 0.0 ? (srcCenter.x - grid.origin().x) / tileSpan : 0.0;
            const double centerTileY = tileSpan > 0.0 ? (grid.origin().y - srcCenter.y) / tileSpan : 0.0;
            const int cxTile = static_cast<int>(std::floor(centerTileX));
            const int cyTile = static_cast<int>(std::floor(centerTileY));
            const int maxHalf = 4;
            minX = std::max(minX, cxTile - maxHalf);
            maxX = std::min(maxX, cxTile + maxHalf);
            minY = std::max(minY, cyTile - maxHalf);
            maxY = std::min(maxY, cyTile + maxHalf);
            const int maxIdx = (z >= 0 && z < 24) ? ((1 << z) - 1) : 0x7fffffff;
            minX = std::max(0, minX);
            maxX = std::min(maxIdx, maxX);
            minY = std::max(0, minY);
            maxY = std::min(maxIdx, maxY);
            if (maxX < minX || maxY < minY || gridExt.isEmpty()) {
                continue;
            }
            QVector<TileCoord> tiles;
            QVector<double> dists;
            for (int ty = minY; ty <= maxY; ++ty) {
                for (int tx = minX; tx <= maxX; ++tx) {
                    const double dx = (tx + 0.5) - centerTileX;
                    const double dy = (ty + 0.5) - centerTileY;
                    tiles.append(TileCoord{z, tx, ty});
                    dists.append(dx * dx + dy * dy);
                }
            }
            // 近中心优先请求
            QVector<int> order(tiles.size());
            for (int i = 0; i < order.size(); ++i) order[i] = i;
            std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
                return dists.at(a) < dists.at(b);
            });
            const std::shared_ptr<const style::MapboxStyle> mbStyle = vtl->mapboxStyle();
            if (mbStyle && mbStyle->isValid()) {
                const int renderTileSize = 512;
                for (int oi : order) {
                    const TileCoord tc = tiles.at(oi);
                    src->requestTile(tc, dists.at(oi));
                    const format::MvtTile mvt = src->getTile(tc);
                    if (mvt.layers.isEmpty()) {
                        continue;
                    }
                    const QImage tileImg = mbStyle->renderTile(mvt, tc.z, renderTileSize, 1.0, true);
                    if (tileImg.isNull()) {
                        continue;
                    }
                    const Extent te = grid.tileExtent(tc);
                    Coordinate corners[4] = {
                        Coordinate(te.minX, te.maxY), Coordinate(te.maxX, te.maxY),
                        Coordinate(te.maxX, te.minY), Coordinate(te.minX, te.minY)};
                    QPointF pts[4];
                    bool ok = true;
                    for (int ci = 0; ci < 4; ++ci) {
                        if (srcProj.compare(view->projectionCode(), Qt::CaseInsensitive) != 0) {
                            corners[ci] = proj::transform(corners[ci], srcProj, view->projectionCode());
                        }
                        if (!projectCoord(corners[ci], ctx, &pts[ci])) {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) {
                        continue;
                    }
                    QPolygonF srcQuad;
                    srcQuad << QPointF(0, 0) << QPointF(tileImg.width(), 0)
                            << QPointF(tileImg.width(), tileImg.height())
                            << QPointF(0, tileImg.height());
                    QPolygonF dstQuad;
                    dstQuad << pts[0] << pts[1] << pts[2] << pts[3];
                    QTransform quad;
                    if (!QTransform::quadToQuad(srcQuad, dstQuad, quad)) {
                        continue;
                    }
                    painter.save();
                    painter.setOpacity(painter.opacity() * entry.opacity);
                    applyLayerClip(painter, vtl, ctx);
                    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                    painter.setTransform(quad, true);
                    painter.drawImage(0, 0, tileImg);
                    painter.restore();
                }
                continue;
            }
            for (int oi : order) {
                const TileCoord tc = tiles.at(oi);
                src->requestTile(tc, dists.at(oi));
                const auto features = src->featuresForTile(tc);
                for (const auto& feature : features) {
                    if (!feature || !feature->geometry() || feature->geometry()->isEmpty()) {
                        continue;
                    }
                    if (!vtl->acceptsFeature(*feature, resolution)) {
                        continue;
                    }
                    if (vtl->extentLimit().isValid()
                        && !feature->geometry()->intersectsExtent(vtl->extentLimit())) {
                        continue;
                    }
                    if (srcProj.compare(view->projectionCode(), Qt::CaseInsensitive) != 0) {
                        feature->geometry()->transform(srcProj, view->projectionCode());
                    }
                    style::StyleList styles = vtl->resolveStyles(*feature, resolution);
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
                            applyLayerClip(painter, vtl, ctx);
                            paintGeometry(painter, st, *feature->geometry(), ctx, feature.get());
                            painter.restore();
                        }
                    }
                    ctx.worldOffsetX = 0.0;
                }
            }
            continue;
        }
        layer::VectorLayer* vl = entry.vector;
        if (!vl || !vl->source() || entry.opacity <= 0.0) {
            continue;
        }
        if (zoom < vl->minZoom() || zoom > vl->maxZoom()) {
            continue;
        }
        if (vl->customFeatureRenderer()) {
            for (const auto& feature : vl->source()->features()) {
                if (!feature || !feature->geometry() || feature->geometry()->isEmpty()) {
                    continue;
                }
                if (!vl->acceptsFeature(*feature, resolution)) {
                    continue;
                }
                for (double offsetX : worldOffsets) {
                    painter.save();
                    painter.setOpacity(painter.opacity() * entry.opacity);
                    ctx.worldOffsetX = offsetX;
                    vl->customFeatureRenderer()(painter, *feature, ctx, entry.opacity);
                    painter.restore();
                }
                ctx.worldOffsetX = 0.0;
            }
            continue;
        }
        for (const auto& feature : vl->source()->features()) {
            if (!feature || !feature->geometry() || feature->geometry()->isEmpty()) {
                continue;
            }
            if (!vl->acceptsFeature(*feature, resolution)) {
                continue;
            }
            if (vl->extentLimit().isValid()
                && !feature->geometry()->intersectsExtent(vl->extentLimit())) {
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
                    applyLayerClip(painter, vl, ctx);
                    paintGeometry(painter, st, *feature->geometry(), ctx, feature.get());
                    painter.restore();
                }
            }
            ctx.worldOffsetX = 0.0;
        }
    }
    painter.restore();
}


namespace {

QVector<Coordinate> densifySymbolLine(const QVector<Coordinate>& coords, double step)
{
    if (coords.size() < 2) {
        return coords;
    }
    const double s = std::max(1e-9, step);
    QVector<Coordinate> out;
    out.reserve(coords.size() * 2);
    for (int i = 0; i + 1 < coords.size(); ++i) {
        const Coordinate& a = coords.at(i);
        const Coordinate& b = coords.at(i + 1);
        out.append(a);
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double len = std::hypot(dx, dy);
        if (len > s && std::isfinite(len)) {
            int n = static_cast<int>(std::ceil(len / s));
            n = std::clamp(n, 1, 512);
            for (int k = 1; k < n; ++k) {
                const double t = static_cast<double>(k) / static_cast<double>(n);
                out.append(Coordinate(a.x + dx * t, a.y + dy * t));
            }
        }
    }
    out.append(coords.last());
    return out;
}

void paintLineSymbolGeometry(QPainter& p, const style::Style& style,
                             const QVector<Coordinate>& coords,
                             const VectorStyleRenderContext& ctx)
{
    if (!style.text) {
        return;
    }
    if (coords.size() < 2) {
        if (coords.size() == 1) {
            QPointF pt;
            if (projectCoord(coords.first(), ctx, &pt)) {
                drawTextAtPoint(p, *style.text, pt, ctx);
            }
        }
        return;
    }
    if (style.text->placement == style::TextPlacement::LineString) {
        QVector<Coordinate> sample = coords;
        if (ctx.elevationSampler) {
            sample = densifySymbolLine(coords, std::max(1e-9, ctx.resolution * 12.0));
        }
        QVector<QPointF> projected;
        buildLinePath(sample, ctx, &projected);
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

void paintSymbolGeometry(QPainter& p, const style::Style& style, const geom::Geometry& geometry,
                         const VectorStyleRenderContext& ctx)
{
    if (geometry.isEmpty()) {
        return;
    }
    switch (geometry.type()) {
    case GeometryType::Point: {
        const auto& pt = static_cast<const geom::Point&>(geometry);
        if (!pt.isEmpty()) {
            paintPointGeometry(p, style, pt.coordinate(), ctx);
        }
        break;
    }
    case GeometryType::MultiPoint: {
        const auto& mp = static_cast<const geom::MultiPoint&>(geometry);
        for (const Coordinate& c : mp.coordinates()) {
            paintPointGeometry(p, style, c, ctx);
        }
        break;
    }
    case GeometryType::LineString: {
        const auto& ls = static_cast<const geom::LineString&>(geometry);
        paintLineSymbolGeometry(p, style, ls.coordinates(), ctx);
        break;
    }
    case GeometryType::MultiLineString: {
        const auto& mls = static_cast<const geom::MultiLineString&>(geometry);
        for (const auto& line : mls.lines()) {
            paintLineSymbolGeometry(p, style, line, ctx);
        }
        break;
    }
    case GeometryType::Polygon: {
        if (style.text) {
            const auto& poly = static_cast<const geom::Polygon&>(geometry);
            QPointF pt;
            if (projectCoord(poly.extent().center(), ctx, &pt)) {
                drawTextAtPoint(p, *style.text, pt, ctx);
            }
        }
        break;
    }
    case GeometryType::MultiPolygon: {
        if (style.text) {
            const auto& mp = static_cast<const geom::MultiPolygon&>(geometry);
            QPointF pt;
            if (projectCoord(mp.extent().center(), ctx, &pt)) {
                drawTextAtPoint(p, *style.text, pt, ctx);
            }
        }
        break;
    }
    case GeometryType::Circle: {
        if (style.text) {
            const auto& circle = static_cast<const geom::Circle&>(geometry);
            QPointF pt;
            if (projectCoord(circle.center(), ctx, &pt)) {
                drawTextAtPoint(p, *style.text, pt, ctx);
            }
        }
        break;
    }
    case GeometryType::GeometryCollection: {
        const auto& gc = static_cast<const geom::GeometryCollection&>(geometry);
        for (const auto& child : gc.geometries()) {
            if (child) {
                paintSymbolGeometry(p, style, *child, ctx);
            }
        }
        break;
    }
    default:
        break;
    }
}

} // namespace

void VectorStyleRenderer::paintSymbols(
    QPainter& painter, const Map& map, const MapCamera& camera,
    std::function<bool(const Coordinate&, double* outZ)> elevationSampler)
{
    const View* view = map.view();
    if (!view || view->mode() == ViewMode::Mode3D) {
        return;
    }
    const QSize viewport = camera.viewportSize();
    if (viewport.width() <= 0 || viewport.height() <= 0) {
        return;
    }
    const QVector<VectorLayerEntry> entries = collectVisibleVectorLayers(map);
    VectorStyleRenderContext ctx;
    ctx.mvp = camera.viewProjection();
    ctx.origin = camera.origin();
    ctx.viewport = viewport;
    ctx.resolution = view->resolution();
    ctx.viewRotation = view->rotation();
    ctx.elevationSampler = std::move(elevationSampler);
    const QVector<double> worldOffsets = computeWorldOffsets(map, camera, viewport);
    const double zoom = view->zoom();
    const double resolution = std::max(1e-12, view->resolution());

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    for (const VectorLayerEntry& entry : entries) {
        layer::VectorLayer* vl = entry.vector;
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
            if (!vl->acceptsFeature(*feature, resolution)) {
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
                    applyLayerClip(painter, vl, ctx);
                    paintSymbolGeometry(painter, st, *feature->geometry(), ctx);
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
