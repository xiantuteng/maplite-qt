#include "maplite/qt/MapWidget.h"

#include "maplite/control/Control.h"
#include "maplite/core/Projection.h"
#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/ModelLoader.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/VectorSource.h"

#include <QBrush>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QSurfaceFormat>
#include <QWheelEvent>
#include <algorithm>
#include <functional>
#include <cmath>

namespace maplite {
namespace qt {

namespace {

void paintRubberHandle(QPainter& p, const QPointF& pos, const style::CircleStyle& handle)
{
    const double radius = std::abs(static_cast<double>(handle.radius));
    const double opacity = std::clamp(static_cast<double>(handle.opacity), 0.0, 1.0);
    if (!(radius > 0.0) || opacity <= 0.0) {
        return;
    }
    const QRectF rect(pos.x() - radius, pos.y() - radius, radius * 2.0, radius * 2.0);
    p.save();
    p.setOpacity(p.opacity() * opacity);
    if (!handle.fill.pattern.isNull()) {
        p.setPen(Qt::NoPen);
        p.setBrush(QBrush(handle.fill.pattern));
        p.drawEllipse(rect);
    } else if (handle.fill.color.alpha() > 0) {
        p.setPen(Qt::NoPen);
        p.setBrush(QBrush(handle.fill.color));
        p.drawEllipse(rect);
    }
    if (handle.stroke.width > 0.0f && handle.stroke.color.alpha() > 0) {
        QPen pen(handle.stroke.color);
        pen.setWidthF(static_cast<qreal>(handle.stroke.width));
        pen.setCapStyle(handle.stroke.lineCap);
        pen.setJoinStyle(handle.stroke.lineJoin);
        p.setBrush(Qt::NoBrush);
        p.setPen(pen);
        p.drawEllipse(rect);
    }
    p.restore();
}

QPen rubberBandPen(const style::Style& sketchStyle)
{
    QPen pen(QColor(20, 110, 230, 235));
    pen.setWidthF(2.0);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    if (sketchStyle.stroke && sketchStyle.stroke->color.alpha() > 0
        && sketchStyle.stroke->width > 0.0f) {
        pen.setColor(sketchStyle.stroke->color);
        pen.setWidthF(std::max<qreal>(1.0, static_cast<qreal>(sketchStyle.stroke->width)));
    }
    return pen;
}

} // namespace

MapWidget::MapWidget(QWidget* parent)
    : QOpenGLWidget(parent)
{
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    setFormat(fmt);
    setContextMenuPolicy(Qt::PreventContextMenu);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);

    map_ = new Map(this);
    auto scaleLine = std::make_shared<ScaleLineControl>();
    scaleLine->setId(QStringLiteral("scale-line"));
    map_->addControl(scaleLine);
    baseMap_ = new source::XYZTileSource(this);
    baseMap_->setPreset(source::BaseMapPreset::OfflineGrid);
    auto tileLayer = std::make_shared<layer::TileLayer>();
    tileLayer->setId(QStringLiteral("basemap"));
    tileLayer->setName(QStringLiteral("Base Map"));
    tileLayer->setSource(baseMap_);
    map_->addLayer(tileLayer);

    vectorSource_ = new source::VectorSource(this);
    auto vectorLayer = std::make_shared<layer::VectorLayer>();
    vectorLayer->setId(QStringLiteral("vectors"));
    vectorLayer->setName(QStringLiteral("Vectors"));
    vectorLayer->setSource(vectorSource_);
    vectorLayer->setZIndex(10);
    {
        style::Style baseStyle;
        baseStyle.fill->color = QColor(46, 160, 110, 96);
        baseStyle.stroke->color = QColor(24, 120, 84, 230);
        baseStyle.stroke->width = 2.0f;
        style::CircleStyle circle;
        circle.radius = 6.0f;
        circle.fill.color = QColor(255, 122, 48, 240);
        circle.stroke.color = QColor(255, 255, 255, 240);
        circle.stroke.width = 1.5f;
        baseStyle.circle = circle;
        vectorLayer->setStyle(baseStyle);
    }
    map_->addLayer(vectorLayer);

    connect(map_->view(), &View::viewChanged, this, QOverload<>::of(&MapWidget::update));
    connect(map_->view(), &View::viewChanged, this, &MapWidget::viewChanged);
    connect(map_->view(), &View::modeChanged, this, &MapWidget::modeChanged);
    connect(map_, &Map::renderRequest, this, QOverload<>::of(&MapWidget::update));
    connect(baseMap_, &source::XYZTileSource::sourceChanged, this, [this]() {
        tileTexturesDirty_ = true;
        pendingTileTextures_.clear();
        update();
    });
    connect(baseMap_, &source::XYZTileSource::renderOptionsChanged, this, [this]() {
        // 像素比/字号变化后旧纹理与位图缓存全部失效。
        tileTexturesDirty_ = true;
        pendingTileTextures_.clear();
        update();
    });
    connect(baseMap_, &source::XYZTileSource::tileReady, this, [this](TileCoord coord, QImage img) {
        const QString key = QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
        pendingTileTextures_.insert(key, PendingTile{coord, img});
        update();
    });
    // 失败瓦片退避冷却结束后重绘，让渲染器对仍在视野内的占位瓦片重新发起请求。
    connect(baseMap_, &source::XYZTileSource::tileRetryRequested, this,
            QOverload<>::of(&MapWidget::update));

    animTimer_.setInterval(16);
    connect(&animTimer_, &QTimer::timeout, this, &MapWidget::onAnimationTick);
    terrainRepaintTimer_.setSingleShot(true);
    terrainRepaintTimer_.setInterval(60);
    connect(&terrainRepaintTimer_, &QTimer::timeout, this, QOverload<>::of(&MapWidget::update));
    lastEffectivePixelRatio_ = effectivePixelRatio();
    frameClock_.start();
    applyDisplayOptions();
}

MapWidget::~MapWidget()
{
    makeCurrent();
    renderer_.release();
    doneCurrent();
}

ViewMode MapWidget::viewMode() const
{
    return map_->view()->mode();
}

void MapWidget::setViewMode(ViewMode mode)
{
    map_->view()->setMode(mode);
}

double MapWidget::centerLon() const
{
    return proj::transform(map_->view()->center(), map_->view()->projectionCode(),
                           QStringLiteral("EPSG:4326"))
        .x;
}

void MapWidget::setCenterLon(double lon)
{
    const QString code = map_->view()->projectionCode();
    Coordinate ll = proj::transform(map_->view()->center(), code, QStringLiteral("EPSG:4326"));
    ll.x = lon;
    map_->view()->setCenter(proj::transform(ll, QStringLiteral("EPSG:4326"), code));
}

double MapWidget::centerLat() const
{
    return proj::transform(map_->view()->center(), map_->view()->projectionCode(),
                           QStringLiteral("EPSG:4326"))
        .y;
}

void MapWidget::setCenterLat(double lat)
{
    const QString code = map_->view()->projectionCode();
    Coordinate ll = proj::transform(map_->view()->center(), code, QStringLiteral("EPSG:4326"));
    ll.y = lat;
    map_->view()->setCenter(proj::transform(ll, QStringLiteral("EPSG:4326"), code));
}

double MapWidget::zoom() const
{
    return map_->view()->zoom();
}

void MapWidget::setZoom(double z)
{
    map_->view()->setZoom(z);
}

double MapWidget::rotationDeg() const
{
    return map_->view()->rotation() * 180.0 / proj::kPi;
}

void MapWidget::setRotationDeg(double deg)
{
    map_->view()->setRotation(deg * proj::kPi / 180.0);
}

double MapWidget::pitchDeg() const
{
    return map_->view()->pitch();
}

void MapWidget::setPitchDeg(double deg)
{
    map_->view()->setPitch(deg);
}

void MapWidget::setVerticalExaggeration(double v)
{
    if (!std::isfinite(v) || v < 0.0) {
        return;
    }
    verticalExaggeration_ = v;
    renderer_.setVerticalExaggeration(v);
    if (auto t = map_->terrainLayer()) {
        t->setVerticalExaggeration(v);
    }
    emit viewChanged();
    update();
}

bool MapWidget::tilePreviewEnabled() const
{
    return renderer_.tilePreviewEnabled();
}

void MapWidget::setTilePreviewEnabled(bool enabled)
{
    if (renderer_.tilePreviewEnabled() == enabled) {
        return;
    }
    renderer_.setTilePreviewEnabled(enabled);
    update();
}

int MapWidget::tileFadeDurationMs() const
{
    return renderer_.tileFadeDurationMs();
}

void MapWidget::setTileFadeDurationMs(int ms)
{
    renderer_.setTileFadeDurationMs(ms);
}

bool MapWidget::diskCacheEnabled() const
{
    return baseMap_->diskCacheEnabled();
}

void MapWidget::setDiskCacheEnabled(bool enabled)
{
    baseMap_->setDiskCacheEnabled(enabled);
}

QString MapWidget::tileCacheDirectory() const
{
    return baseMap_->cacheDirectory();
}

void MapWidget::setTileCacheDirectory(const QString& dir)
{
    baseMap_->setCacheDirectory(dir);
}

void MapWidget::setDisplayScaleMode(DisplayScaleMode mode)
{
    switch (mode) {
    case DisplayScaleMode::Auto:
    case DisplayScaleMode::Percent100:
    case DisplayScaleMode::Percent125:
    case DisplayScaleMode::Percent150:
    case DisplayScaleMode::Percent200:
        break;
    default:
        return;
    }
    if (displayScaleMode_ == mode) {
        return;
    }
    displayScaleMode_ = mode;
    applyDisplayOptions();
    update();
}

void MapWidget::setDisplayScalePercent(int percent)
{
    switch (percent) {
    case 0:
        setDisplayScaleMode(DisplayScaleMode::Auto);
        break;
    case 100:
        setDisplayScaleMode(DisplayScaleMode::Percent100);
        break;
    case 125:
        setDisplayScaleMode(DisplayScaleMode::Percent125);
        break;
    case 150:
        setDisplayScaleMode(DisplayScaleMode::Percent150);
        break;
    case 200:
        setDisplayScaleMode(DisplayScaleMode::Percent200);
        break;
    default:
        break;
    }
}

double MapWidget::userDisplayScale() const
{
    if (displayScaleMode_ == DisplayScaleMode::Auto) {
        return 1.0;
    }
    return static_cast<double>(displayScaleMode_) / 100.0;
}

double MapWidget::devicePixelRatio() const
{
    return std::clamp(static_cast<double>(devicePixelRatioF()), 1.0, 4.0);
}

double MapWidget::effectivePixelRatio() const
{
    return std::clamp(devicePixelRatio() * userDisplayScale(), 1.0, 4.0);
}

double MapWidget::effectiveLabelScale() const
{
    return userDisplayScale();
}

bool MapWidget::screenSpaceLabelsEnabled() const
{
    return baseMap_ ? baseMap_->screenSpaceLabelsEnabled() : false;
}

void MapWidget::setScreenSpaceLabelsEnabled(bool enabled)
{
    if (!baseMap_ || baseMap_->screenSpaceLabelsEnabled() == enabled) {
        renderer_.setScreenLabelsEnabled(enabled);
        return;
    }
    baseMap_->setScreenSpaceLabelsEnabled(enabled);
    renderer_.setScreenLabelsEnabled(enabled);
    update();
}

double MapWidget::tileZoomBiasForSource() const
{
    if (!baseMap_) {
        return 0.0;
    }
    const source::BaseMapPreset preset = baseMap_->preset();
    // 矢量源与离线占位网格不做缩放偏移；栅格底图按显示倍率取 log2 层级。
    if (preset == source::BaseMapPreset::OfflineGrid
        || preset == source::BaseMapPreset::MapLibreVector
        || preset == source::BaseMapPreset::OsmVector
        || preset == source::BaseMapPreset::MapTilerVector
        || preset == source::BaseMapPreset::MapTilerV4Vector) {
        return 0.0;
    }
    const double user = userDisplayScale();
    if (user <= 1.01) {
        return 0.0;
    }
    return static_cast<double>(std::lround(std::log2(user)));
}

void MapWidget::updateTileTextureBudget()
{
    const int r = std::max(1, static_cast<int>(std::lround(effectivePixelRatio())));
    // 高分屏单张纹理显存占用按 r^2 增长，动态降低纹理数量预算。
    const int budget = std::max(64, 256 / (r * r));
    renderer_.setTileTextureCacheCapacity(budget);
}

void MapWidget::applyDisplayOptions(bool force)
{
    Q_UNUSED(force);
    const double user = userDisplayScale();
    const double pr = effectivePixelRatio();
    if (baseMap_) {
        baseMap_->setPixelRatio(pr);
        baseMap_->setLabelScale(user);
    }
    renderer_.setPixelRatio(pr);
    renderer_.setLabelScale(user);
    renderer_.setTileZoomBias(tileZoomBiasForSource());
    renderer_.setScreenLabelsEnabled(screenSpaceLabelsEnabled());
    if (std::abs(pr - lastEffectivePixelRatio_) > 1e-4) {
        lastEffectivePixelRatio_ = pr;
        updateTileTextureBudget();
    }
}

void MapWidget::drawVectorFeatures()
{
    if (!map_ || !glReady_ || map_->view()->mode() == ViewMode::Mode3D) {
        return;
    }
    QPainter p(this);
    if (renderer_.vectorsDrawnToTerrain()) {
        // C 方案：线/面几何由 GL 贴地管线绘制，这里只叠加屏幕空间点符号与注记。
        std::function<bool(const Coordinate&, double*)> symbolElevation;
        if (terrain_ && terrain_->isValid()) {
            const QString projCode = map_->view()->projectionCode();
            const bool isWebMercator =
                projCode.compare(QStringLiteral("EPSG:3857"), Qt::CaseInsensitive) == 0;
            const double ve = std::max(0.5, verticalExaggeration_);
            std::shared_ptr<source::TerrainSource> terrain = terrain_;
            symbolElevation = [terrain, projCode, isWebMercator, ve](
                                  const Coordinate& c, double* outZ) {
                if (!terrain || !terrain->isValid()) {
                    return false;
                }
                const Coordinate ll = isWebMercator
                    ? proj::toLonLat(c)
                    : proj::transform(c, projCode, QStringLiteral("EPSG:4326"));
                if (!ll.isFinite()) {
                    return false;
                }
                float elev = 0.f;
                if (!terrain->sampleElevation(ll.x, ll.y, elev) || !std::isfinite(elev)) {
                    return false;
                }
                if (outZ) {
                    *outZ = static_cast<double>(elev) * ve;
                }
                return true;
            };
        }
        render::VectorStyleRenderer::paintSymbols(p, *map_, camera_, symbolElevation);
    } else {
        render::VectorStyleRenderer::paint(p, *map_, camera_);
    }

    // 绘制中橡皮筋：草图几何 + 已落顶点句柄 + 跟随光标的弹性预览段。
    render::VectorStyleRenderContext ctx;
    ctx.mvp = camera_.viewProjection();
    ctx.origin = camera_.origin();
    ctx.viewport = camera_.viewportSize();
    ctx.resolution = map_->view()->resolution();
    ctx.viewRotation = map_->view()->rotation();

    auto project = [&ctx](const Coordinate& c, QPointF* out) {
        return render::VectorStyleRenderer::projectPoint(c, ctx.origin, ctx.mvp, ctx.viewport, out);
    };

    for (const auto& interaction : map_->interactions()) {
        auto* draw = dynamic_cast<DrawInteraction*>(interaction.get());
        if (!draw || !draw->active()) {
            continue;
        }
        const bool hasPreviewSketch = draw->sketch()
            && (draw->drawing()
                || (draw->drawType() == DrawType::Point && draw->drawing() == false));
        if (!hasPreviewSketch) {
            continue;
        }
        const style::Style& sketchStyle = draw->sketchStyle();
        render::VectorStyleRenderer::paintGeometry(p, sketchStyle, *draw->sketch(), ctx);

        style::CircleStyle handle;
        if (sketchStyle.circle) {
            handle = *sketchStyle.circle;
        } else {
            handle.radius = 4.5f;
            handle.fill = style::Fill{QColor(255, 255, 255, 240)};
            handle.stroke = style::Stroke{QColor(20, 110, 230, 255), 2.0f};
        }
        const QPen rubberPen = rubberBandPen(sketchStyle);
        const QVector<Coordinate>& vertices = draw->vertices();

        if (draw->drawType() == DrawType::Circle) {
            if (!draw->drawing() || vertices.isEmpty()) {
                continue;
            }
            QPointF centerPt;
            QPointF edgePt;
            const bool okCenter = project(vertices.first(), &centerPt);
            const bool okEdge = project(draw->cursor(), &edgePt);
            if (okCenter && okEdge) {
                p.save();
                p.setPen(rubberPen);
                p.drawLine(centerPt, edgePt);
                p.restore();
            }
            if (okCenter) {
                paintRubberHandle(p, centerPt, handle);
            }
            if (okEdge) {
                paintRubberHandle(p, edgePt, handle);
            }
            continue;
        }

        if (draw->drawType() == DrawType::LineString
            || draw->drawType() == DrawType::Polygon) {
            if (!draw->drawing()) {
                continue;
            }
            QVector<QPointF> vertexPoints;
            for (const Coordinate& v : vertices) {
                QPointF pt;
                if (project(v, &pt)) {
                    vertexPoints.append(pt);
                    paintRubberHandle(p, pt, handle);
                }
            }
            QPointF cursorPt;
            if (!vertices.isEmpty() && project(draw->cursor(), &cursorPt)) {
                QPointF lastPt;
                if (project(vertices.last(), &lastPt)) {
                    p.save();
                    p.setPen(rubberPen);
                    p.drawLine(lastPt, cursorPt);
                    if (draw->drawType() == DrawType::Polygon && !vertexPoints.isEmpty()) {
                        p.drawLine(cursorPt, vertexPoints.first());
                    }
                    p.restore();
                }
                paintRubberHandle(p, cursorPt, handle);
            }
        }
    }
    p.end();
}

bool MapWidget::hasActiveDrawPreview() const
{
    if (!map_) {
        return false;
    }
    for (const auto& interaction : map_->interactions()) {
        auto* draw = dynamic_cast<DrawInteraction*>(interaction.get());
        if (draw && draw->active() && (draw->drawing() || draw->drawType() == DrawType::Point)) {
            return true;
        }
    }
    return false;
}

void MapWidget::drawScreenLabels()
{
    QVector<render::MapRenderer::ScreenLabel> labels = renderer_.takeScreenLabels();
    if (labels.isEmpty()) {
        return;
    }
    std::sort(labels.begin(), labels.end(),
              [](const render::MapRenderer::ScreenLabel& a,
                 const render::MapRenderer::ScreenLabel& b) {
                  if (a.zoom != b.zoom) {
                      return a.zoom > b.zoom;
                  }
                  if (a.hasCustomStyle != b.hasCustomStyle) {
                      return a.hasCustomStyle;
                  }
                  if (a.layerOrder != b.layerOrder) {
                      return a.layerOrder > b.layerOrder;
                  }
                  if (a.sortKey != b.sortKey) {
                      return a.sortKey < b.sortKey;
                  }
                  if (a.priority != b.priority) {
                      return a.priority < b.priority;
                  }
                  return a.text < b.text;
              });

    const double labelScale = effectiveLabelScale();
    const int baseFontPixels = std::max(
        10, static_cast<int>(std::lround(13.0 * labelScale)));
    const qreal dpr = std::max<qreal>(1.0, devicePixelRatio());
    if (labelCacheFontPixels_ != baseFontPixels || !qFuzzyCompare(labelCacheDpr_, dpr)) {
        labelImageCache_.setMaxCost(512);
        labelImageCache_.clear();
        labelCacheFontPixels_ = baseFontPixels;
        labelCacheDpr_ = dpr;
    }

    QPainter p(this);
    QFont baseFont = p.font();

    QVector<QRectF> occupied;
    occupied.reserve(160);
    int drawn = 0;
    const int maxChecked = std::min(static_cast<int>(labels.size()), 600);
    for (int i = 0; i < maxChecked && drawn < 160; ++i) {
        const auto& label = labels.at(i);
        if (label.text.isEmpty()) {
            continue;
        }
        const int fontPixels = label.hasCustomStyle
            ? std::max(9, static_cast<int>(std::lround(label.fontSize * labelScale)))
            : baseFontPixels;
        const int fontWeight = label.hasCustomStyle ? label.fontWeight : static_cast<int>(QFont::Medium);
        const QColor textColor = label.hasCustomStyle ? label.textColor : QColor(26, 36, 52);
        const QColor haloColor = label.hasCustomStyle ? label.haloColor : QColor(255, 255, 255, 245);
        const double halo = label.hasCustomStyle
            ? std::max(0.0, label.haloWidth * labelScale * 2.0)
            : std::max(2.0, labelScale * 2.2);
        const int pad = (halo > 0.1 && haloColor.alpha() > 0)
            ? static_cast<int>(std::ceil(halo)) + 1
            : 1;

        QFont f = baseFont;
        f.setPixelSize(fontPixels);
        f.setWeight(static_cast<QFont::Weight>(fontWeight));
        const QFontMetricsF fm(f);
        const double lineH = fm.height();
        const double ascent = fm.ascent();
        const double textW = fm.horizontalAdvance(label.text);

        // 带样式的 GL 标签以锚点居中；旧标签维持右上方偏移。
        const QPointF origin = label.hasCustomStyle
            ? QPointF(label.pos.x() - textW * 0.5, label.pos.y() - lineH * 0.5)
            : QPointF(label.pos.x() + 4.0, label.pos.y() - 4.0 - lineH);
        const QRectF box(origin.x() - pad, origin.y() - pad,
                         textW + pad * 2.0, lineH + pad * 2.0);
        bool collides = false;
        for (const QRectF& r : occupied) {
            if (r.intersects(box)) {
                collides = true;
                break;
            }
        }
        if (collides) {
            continue;
        }
        occupied.append(box);

        // 缓存键包含文字、字号、字重、文字色、光晕色及光晕宽度，避免复用错误样式位图。
        const QString cacheKey = label.hasCustomStyle
            ? QStringLiteral("%1|%2|%3|%4|%5|%6")
                  .arg(label.text)
                  .arg(fontPixels)
                  .arg(fontWeight)
                  .arg(textColor.rgba(), 0, 16)
                  .arg(haloColor.rgba(), 0, 16)
                  .arg(static_cast<int>(std::lround(halo * 10.0)))
            : label.text;
        QImage* cached = labelImageCache_.object(cacheKey);
        if (!cached) {
            const int imgW = std::max(1, static_cast<int>(std::ceil(textW)) + pad * 2);
            const int imgH = std::max(1, static_cast<int>(std::ceil(lineH)) + pad * 2);
            auto* img = new QImage(static_cast<int>(std::ceil(imgW * dpr)),
                                   static_cast<int>(std::ceil(imgH * dpr)),
                                   QImage::Format_ARGB32_Premultiplied);
            img->setDevicePixelRatio(dpr);
            img->fill(Qt::transparent);

            QPainter lp(img);
            lp.setRenderHint(QPainter::Antialiasing, true);
            lp.setRenderHint(QPainter::TextAntialiasing, true);
            lp.setFont(f);
            const QPointF baseline(pad, pad + ascent);
            if (halo > 0.1 && haloColor.alpha() > 0) {
                QPainterPath path;
                path.addText(baseline, f, label.text);
                QPen haloPen(haloColor, halo, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin);
                lp.setPen(haloPen);
                lp.setBrush(Qt::NoBrush);
                lp.drawPath(path);
            }
            lp.setPen(textColor);
            lp.setBrush(Qt::NoBrush);
            lp.drawText(baseline, label.text);
            lp.end();

            labelImageCache_.insert(cacheKey, img);
            cached = img;
        }
        p.drawImage(QPointF(origin.x() - pad, origin.y() - pad), *cached);
        ++drawn;
    }
    p.end();
}

void MapWidget::toggleViewMode()
{
    setViewMode(viewMode() == ViewMode::Mode2D ? ViewMode::Mode3D : ViewMode::Mode2D);
}

void MapWidget::zoomIn()
{
    setZoom(zoom() + 1.0);
}

void MapWidget::zoomOut()
{
    setZoom(zoom() - 1.0);
}

bool MapWidget::starFieldEnabled() const
{
    return renderer_.starFieldEnabled();
}

void MapWidget::setStarFieldEnabled(bool enabled)
{
    renderer_.setStarFieldEnabled(enabled);
    update();
}

bool MapWidget::starFieldInteractive() const
{
    return renderer_.starFieldInteractive();
}

void MapWidget::setStarFieldInteractive(bool enabled)
{
    renderer_.setStarFieldInteractive(enabled);
    if (!enabled) {
        renderer_.setHoveredCelestialId(QString());
        unsetCursor();
    }
    update();
}

void MapWidget::setInertiaEnabled(bool enabled)
{
    inertiaEnabled_ = enabled;
    if (!enabled) {
        const bool wasInertia = inertiaActive_;
        inertiaActive_ = false;
        inertiaVelX_ = 0.0;
        inertiaVelY_ = 0.0;
        if (!flyActive_) {
            animTimer_.stop();
        }
        if (wasInertia) {
            update();
        }
    }
}

void MapWidget::stopAnimations()
{
    const bool wasInertia = inertiaActive_;
    inertiaActive_ = false;
    inertiaVelX_ = 0.0;
    inertiaVelY_ = 0.0;
    flyActive_ = false;
    animTimer_.stop();
    if (wasInertia) {
        update();
    }
}

void MapWidget::ensureAnimTimerRunning()
{
    if (!animTimer_.isActive()) {
        animTickTimer_.restart();
        animTimer_.start();
    }
}

void MapWidget::onAnimationTick()
{
    const double dt = std::clamp(animTickTimer_.restart() / 1000.0, 0.001, 0.05);

    if (flyActive_) {
        const double u = std::clamp(
            static_cast<double>(flyTimer_.elapsed()) / std::max(1, flyDurationMs_), 0.0, 1.0);
        // Cubic ease-in-out
        const double ease = (u < 0.5)
            ? (4.0 * u * u * u)
            : (1.0 - std::pow(-2.0 * u + 2.0, 3.0) / 2.0);
        const Coordinate c(
            flyStartCenter_.x + (flyTargetCenter_.x - flyStartCenter_.x) * ease,
            flyStartCenter_.y + (flyTargetCenter_.y - flyStartCenter_.y) * ease,
            0.0);
        const double parabolicDip = flyZoomDip_ * 4.0 * u * (1.0 - u);
        const double z = flyStartZoom_ + (flyTargetZoom_ - flyStartZoom_) * ease - parabolicDip;

        map_->view()->setCenter(c);
        map_->view()->setZoom(z);
        if (viewMode() == ViewMode::Mode3D) {
            map_->view()->setPitch(flyStartPitch_ + (flyTargetPitch_ - flyStartPitch_) * ease);
        }

        if (u >= 1.0) {
            flyActive_ = false;
            emit flyFinished();
        }
    } else if (inertiaActive_) {
        Coordinate c = map_->view()->center();
        c.x += inertiaVelX_ * dt;
        c.y += inertiaVelY_ * dt;
        map_->view()->setCenter(c);

        const double damping = std::exp(-5.0 * dt);
        inertiaVelX_ *= damping;
        inertiaVelY_ *= damping;

        const double speed = std::hypot(inertiaVelX_, inertiaVelY_);
        const double stopThreshold = 2.0 * map_->view()->resolution();
        if (speed < stopThreshold) {
            inertiaActive_ = false;
            inertiaVelX_ = 0.0;
            inertiaVelY_ = 0.0;
            update();
        }
    }

    if (!flyActive_ && !inertiaActive_) {
        animTimer_.stop();
    }
}

void MapWidget::flyTo(double lon, double lat, double z, double pitch)
{
    stopAnimations();
    map_->view()->setCenter(proj::transform(Coordinate(lon, lat), QStringLiteral("EPSG:4326"),
                                            map_->view()->projectionCode()));
    map_->view()->setZoom(z);
    if (viewMode() == ViewMode::Mode3D) {
        map_->view()->setPitch(pitch);
    }
}

void MapWidget::flyToAnimated(double lon, double lat, double z, double pitch, int durationMs)
{
    stopAnimations();
    const Coordinate target = proj::transform(Coordinate(lon, lat), QStringLiteral("EPSG:4326"),
                                              map_->view()->projectionCode());
    if (durationMs <= 0) {
        flyTo(lon, lat, z, pitch);
        emit flyFinished();
        return;
    }
    flyStartCenter_ = map_->view()->center();
    flyTargetCenter_ = target;
    flyStartZoom_ = map_->view()->zoom();
    flyTargetZoom_ = std::clamp(z, View::kMinZoom, View::kMaxZoom);
    flyStartPitch_ = map_->view()->pitch();
    flyTargetPitch_ = pitch;
    flyDurationMs_ = durationMs;

    const double dist = std::hypot(flyTargetCenter_.x - flyStartCenter_.x,
                                   flyTargetCenter_.y - flyStartCenter_.y);
    const double viewSpan = std::max(1.0, static_cast<double>(std::max(width(), height()))
                                              * map_->view()->resolution());
    flyZoomDip_ = std::min(4.0, std::log2(1.0 + dist / (viewSpan * 0.5)) * 0.8);

    flyActive_ = true;
    flyTimer_.restart();
    ensureAnimTimerRunning();
}

void MapWidget::fitExtent(double minLon, double minLat, double maxLon, double maxLat)
{
    const QString code = map_->view()->projectionCode();
    const Coordinate a = proj::transform(Coordinate(minLon, minLat), QStringLiteral("EPSG:4326"), code);
    const Coordinate b = proj::transform(Coordinate(maxLon, maxLat), QStringLiteral("EPSG:4326"), code);
    map_->view()->fitExtent(Extent(std::min(a.x, b.x), std::min(a.y, b.y),
                                   std::max(a.x, b.x), std::max(a.y, b.y)),
                            std::max(1, width()), std::max(1, height()), 32.0);
}

void MapWidget::setBaseMapPreset(int preset)
{
    baseMap_->setPreset(static_cast<source::BaseMapPreset>(preset));
    // 切换到栅格/矢量源后需要同步缩放偏移与高分屏内容参数。
    applyDisplayOptions(true);
    update();
}

void MapWidget::setProjectionCode(const QString& code)
{
    map_->view()->setProjection(code);
    update();
}

bool MapWidget::loadTerrainFile(const QString& path)
{
    auto ascii = std::make_shared<source::AsciiGridTerrainSource>();
    if (!ascii->load(path)) {
#if defined(MLQT_HAVE_GDAL) && MLQT_HAVE_GDAL
        auto gdal = std::make_shared<source::GdalTerrainSource>();
        if (!gdal->load(path)) {
            return false;
        }
        terrain_ = gdal;
#else
        return false;
#endif
    } else {
        terrain_ = ascii;
    }

    auto layer = map_->terrainLayer();
    if (!layer) {
        layer = std::make_shared<layer::TerrainLayer>();
        layer->setId(QStringLiteral("terrain"));
        layer->setName(QStringLiteral("Terrain"));
        layer->setZIndex(5);
        map_->addLayer(layer);
    }
    layer->setTerrainSource(terrain_);
    layer->setVerticalExaggeration(verticalExaggeration_);
    onlineTerrainEnabled_ = false;
    if (onlineTerrain_) {
        onlineTerrain_->setEnabled(false);
    }
    renderer_.setTerrainSource(terrain_);
    emit terrainLoaded(path);
    emit onlineTerrainChanged(false);
    update();
    return true;
}

bool MapWidget::onlineTerrainEnabled() const
{
    return onlineTerrainEnabled_;
}

void MapWidget::setOnlineTerrainEnabled(bool enabled)
{
    if (onlineTerrainEnabled_ == enabled) {
        return;
    }
    onlineTerrainEnabled_ = enabled;
    if (enabled) {
        if (!onlineTerrain_) {
            onlineTerrain_ = std::make_shared<source::OnlineTerrainSource>();
            connect(onlineTerrain_.get(), &source::OnlineTerrainSource::tileReady, this,
                    [this](const TileCoord&) {
                        if (!terrainRepaintTimer_.isActive()) {
                            terrainRepaintTimer_.start();
                        }
                    });
        }
        onlineTerrain_->setEnabled(true);
        terrain_ = onlineTerrain_;
        auto layer = map_->terrainLayer();
        if (!layer) {
            layer = std::make_shared<layer::TerrainLayer>();
            layer->setId(QStringLiteral("terrain"));
            layer->setName(QStringLiteral("Online Terrain (Global)"));
            layer->setZIndex(5);
            map_->addLayer(layer);
        } else {
            layer->setName(QStringLiteral("Online Terrain (Global)"));
        }
        layer->setTerrainSource(terrain_);
        layer->setVerticalExaggeration(verticalExaggeration_);
        renderer_.setTerrainSource(terrain_);
    } else {
        if (onlineTerrain_) {
            onlineTerrain_->setEnabled(false);
        }
        if (terrain_ == onlineTerrain_) {
            terrain_.reset();
            renderer_.setTerrainSource(nullptr);
            if (auto layer = map_->terrainLayer()) {
                layer->setTerrainSource(nullptr);
            }
        }
    }
    emit onlineTerrainChanged(enabled);
    update();
}

void MapWidget::setOnlineTerrainUrlTemplate(const QString& urlTemplate)
{
    if (!onlineTerrain_) {
        onlineTerrain_ = std::make_shared<source::OnlineTerrainSource>();
        connect(onlineTerrain_.get(), &source::OnlineTerrainSource::tileReady, this,
                [this](const TileCoord&) {
                    if (!terrainRepaintTimer_.isActive()) {
                        terrainRepaintTimer_.start();
                    }
                });
    }
    onlineTerrain_->setUrlTemplate(urlTemplate);
    if (onlineTerrainEnabled_) {
        update();
    }
}

bool MapWidget::loadModelFile(const QString& path, double lon, double lat)
{
    auto asset = source::loadModelFile(path);
    if (!asset) {
        return false;
    }
    auto layer = map_->model3DLayer();
    if (!layer) {
        layer = std::make_shared<layer::Model3DLayer>();
        layer->setId(QStringLiteral("models"));
        layer->setName(QStringLiteral("Models"));
        layer->setZIndex(20);
        map_->addLayer(layer);
    }
    source::ModelInstance inst;
    inst.id = QStringLiteral("model-%1").arg(layer->instances().size() + 1);
    inst.name = QFileInfo(path).fileName();
    inst.assetPath = path;
    inst.lon = lon;
    inst.lat = lat;
    inst.clampToTerrain = true;
    inst.scale = 50.0;
    layer->addInstance(inst, asset);
    if (glReady_) {
        renderer_.addModel(inst, asset);
    }
    emit modelLoaded(inst.id, path);
    update();
    return true;
}

bool MapWidget::loadGeoJsonFile(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray data = f.readAll();
    format::GeoJsonFormat fmt;
    format::GeoJsonReadOptions opt;
    opt.dataProjection = QStringLiteral("EPSG:4326");
    opt.featureProjection = map_->view()->projectionCode();
    const auto features = fmt.readFeatures(data, opt);
    if (features.isEmpty()) {
        return false;
    }
    vectorSource_->addFeatures(features);
    update();
    return true;
}

float MapWidget::sampleElevation(double lon, double lat) const
{
    if (!terrain_ || !terrain_->isValid()) {
        return 0.f;
    }
    float e = 0.f;
    if (terrain_->sampleElevation(lon, lat, e)) {
        return e;
    }
    return 0.f;
}

void MapWidget::syncRendererSources()
{
    renderer_.setBaseMapSource(baseMap_);
    renderer_.setTerrainSource(terrain_);
    renderer_.setVerticalExaggeration(verticalExaggeration_);
    if (auto t = map_->terrainLayer()) {
        renderer_.setTerrainRenderMode(t->renderMode());
    }
}

void MapWidget::initializeGL()
{
    gl_ = getGL33Functions(context());
    if (!gl_) {
        return;
    }
    gl_->initializeOpenGLFunctions();
    glReady_ = renderer_.initialize(gl_);
    syncRendererSources();
    applyDisplayOptions(true);
    if (auto models = map_->model3DLayer()) {
        renderer_.clearModels();
        const auto& instances = models->instances();
        const auto& assets = models->assets();
        for (int i = 0; i < instances.size() && i < assets.size(); ++i) {
            renderer_.addModel(instances[i], assets[i]);
        }
    }
}

void MapWidget::resizeGL(int w, int h)
{
    camera_.setViewportSize(QSize(std::max(1, w), std::max(1, h)));
    if (map_) {
        map_->setViewportSize(w, h);
    }
    if (gl_) {
        const qreal dpr = devicePixelRatioF();
        gl_->glViewport(0, 0, static_cast<GLsizei>(w * dpr), static_cast<GLsizei>(h * dpr));
    }
    // 跨屏拖动时设备像素比可能变化，及时重算内容像素比。
    applyDisplayOptions();
}

void MapWidget::syncCamera()
{
    camera_.setViewportSize(size());

    const bool terrainRelief = viewMode() == ViewMode::Mode2D && pitchDeg() > 10.0 && terrain_
                               && terrain_->isValid();
    if (!terrainRelief) {
        // 3D、低倾角或无有效地形时立即回到零平面。
        cameraElevation_ = 0.0;
    } else if (dragging_ || inertiaActive_) {
        // 拖拽与惯性期间冻结相机高度，避免跨峰谷时可见跳变。
    } else {
        const Coordinate ll = proj::transform(map_->view()->center(), map_->view()->projectionCode(),
                                              QStringLiteral("EPSG:4326"));
        const double centerElev =
            static_cast<double>(sampleElevation(ll.x, ll.y)) * verticalExaggeration_;
        const double res = map_->view()->resolution();
        const double h = std::max(1, size().height());
        constexpr double fovY = 45.0 * proj::kPi / 180.0;
        const double distance = (h * res) / (2.0 * std::tan(fovY * 0.5));
        const double pitchRad = pitchDeg() * proj::kPi / 180.0;
        const double eyeZFromZero = distance * std::cos(pitchRad);
        const double minClearance = std::max(10.0, std::max(1.0, distance * 0.005));
        double targetElevation = 0.0;
        if (eyeZFromZero < centerElev + minClearance) {
            targetElevation = std::max(0.0, centerElev - eyeZFromZero + minClearance);
        }

        constexpr double kElevEpsilon = 0.5;
        const double gap = targetElevation - cameraElevation_;
        if (std::abs(gap) <= kElevEpsilon) {
            cameraElevation_ = targetElevation;
        } else {
            // 空闲时指数平滑逼近目标高度，并限制单帧步长，避免松手后突变。
            constexpr double kEaseAlpha = 0.22;
            double step = gap * kEaseAlpha;
            const double maxStep =
                std::max(20.0, std::max(distance * 0.18, std::abs(targetElevation) * 0.06));
            step = std::clamp(step, -maxStep, maxStep);
            if (std::abs(step) > std::abs(gap)) {
                step = gap;
            }
            cameraElevation_ += step;
            if (std::abs(targetElevation - cameraElevation_) > kElevEpsilon
                && !elevationSettleScheduled_) {
                elevationSettleScheduled_ = true;
                QTimer::singleShot(16, this, [this]() {
                    elevationSettleScheduled_ = false;
                    update();
                });
            }
        }
    }

    camera_.updateFromView(*map_->view(), cameraElevation_);
}

void MapWidget::paintGL()
{
    if (!glReady_ || !gl_) {
        return;
    }
    if (fpsDisplayEnabled_) {
        if (!frameClock_.isValid()) {
            frameClock_.start();
        }
        frameRateMonitor_.recordFrame(frameClock_.nsecsElapsed() * 1e-9);
    }
    applyDisplayOptions();
    if (tileTexturesDirty_) {
        renderer_.clearTileTextures();
        tileTexturesDirty_ = false;
    }
    if (!pendingTileTextures_.isEmpty()) {
        for (auto it = pendingTileTextures_.begin(); it != pendingTileTextures_.end(); ++it) {
            renderer_.updateTileTexture(it.value().coord, it.value().image);
        }
        pendingTileTextures_.clear();
    }
    syncCamera();
    if (map_) {
        map_->setViewportSize(width(), height());
    }
    syncRendererSources();
    renderer_.render(*map_, camera_);
    drawVectorFeatures();
    drawScreenLabels();
    drawScaleLineHud();
    drawFpsHud();
    if (renderer_.hasActiveTileFades() && !fadeRepaintScheduled_) {
        fadeRepaintScheduled_ = true;
        QTimer::singleShot(16, this, [this]() {
            fadeRepaintScheduled_ = false;
            update();
        });
    }
}

bool MapWidget::dispatchInteractionsPointerDown(const QPointF& pixel, Qt::MouseButton button,
                                               Qt::KeyboardModifiers modifiers)
{
    if (!map_) {
        return false;
    }
    bool consumed = false;
    for (const auto& interaction : map_->interactions()) {
        if (interaction && interaction->active()
            && interaction->handlePointerDown(pixel, button, modifiers)) {
            consumed = true;
        }
    }
    return consumed;
}

bool MapWidget::dispatchInteractionsPointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers)
{
    if (!map_) {
        return false;
    }
    bool consumed = false;
    for (const auto& interaction : map_->interactions()) {
        if (interaction && interaction->active()
            && interaction->handlePointerMove(pixel, modifiers)) {
            consumed = true;
        }
    }
    return consumed;
}

bool MapWidget::dispatchInteractionsPointerUp(const QPointF& pixel, Qt::MouseButton button,
                                              Qt::KeyboardModifiers modifiers)
{
    if (!map_) {
        return false;
    }
    bool consumed = false;
    for (const auto& interaction : map_->interactions()) {
        if (interaction && interaction->active()
            && interaction->handlePointerUp(pixel, button, modifiers)) {
            consumed = true;
        }
    }
    return consumed;
}

void MapWidget::setScaleLineEnabled(bool enabled)
{
    if (scaleLineEnabled_ == enabled) {
        return;
    }
    scaleLineEnabled_ = enabled;
    update();
}

void MapWidget::setFpsDisplayEnabled(bool enabled)
{
    if (fpsDisplayEnabled_ == enabled) {
        return;
    }
    fpsDisplayEnabled_ = enabled;
    if (enabled) {
        frameRateMonitor_.reset();
        frameClock_.restart();
    }
    update();
}

void MapWidget::drawFpsHud()
{
    if (!fpsDisplayEnabled_ || width() < 220 || height() < 130) {
        return;
    }
    const qreal panelW = 200.0;
    const qreal panelH = 94.0;
    const qreal margin = 10.0;
    const QRectF panel(width() - panelW - margin, margin, panelW, panelH);

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    // 面板底与边框
    p.setPen(QPen(QColor(255, 255, 255, 45), 1.0));
    p.setBrush(QColor(16, 20, 26, 205));
    p.drawRoundedRect(panel, 6.0, 6.0);

    const bool hasSample = frameRateMonitor_.hasSample();
    const double fps = frameRateMonitor_.currentFps();
    QColor accent(90, 200, 250);
    if (hasSample) {
        if (fps >= 55.0) {
            accent = QColor(76, 209, 120);
        } else if (fps >= 30.0) {
            accent = QColor(255, 196, 61);
        } else {
            accent = QColor(255, 96, 96);
        }
    }

    // 标题：当前帧率 + 帧耗时
    QFont headerFont = p.font();
    headerFont.setPixelSize(12);
    headerFont.setBold(true);
    p.setFont(headerFont);
    p.setPen(QColor(240, 244, 248));
    const QString fpsText = hasSample
        ? QStringLiteral("FPS %1").arg(fps, 0, 'f', 1)
        : QStringLiteral("FPS --");
    p.drawText(QPointF(panel.left() + 12.0, panel.top() + 21.0), fpsText);

    QFont smallFont = p.font();
    smallFont.setPixelSize(10);
    smallFont.setBold(false);
    p.setFont(smallFont);
    if (hasSample) {
        const QString msText =
            QStringLiteral("%1 ms").arg(frameRateMonitor_.frameTimeMs(), 0, 'f', 1);
        const QFontMetricsF fm(smallFont);
        p.setPen(QColor(170, 182, 194));
        p.drawText(QPointF(panel.right() - 12.0 - fm.horizontalAdvance(msText),
                           panel.top() + 21.0),
                   msText);
    }

    // 曲线区域
    const QRectF graph(panel.left() + 12.0, panel.top() + 30.0, panel.width() - 24.0,
                       panel.height() - 42.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 70));
    p.drawRoundedRect(graph, 3.0, 3.0);

    const QVector<float>& history = frameRateMonitor_.history();
    double scaleMax = 60.0;
    for (float v : history) {
        scaleMax = std::max(scaleMax, static_cast<double>(v));
    }
    scaleMax = std::ceil(scaleMax / 30.0) * 30.0;
    if (!(scaleMax > 0.0)) {
        scaleMax = 60.0;
    }

    // 参考线（30 / 60 / 120 FPS）
    p.setPen(QPen(QColor(255, 255, 255, 32), 1.0, Qt::DashLine));
    for (double level : {30.0, 60.0, 120.0}) {
        if (level < scaleMax) {
            const qreal y = graph.bottom() - (level / scaleMax) * graph.height();
            p.drawLine(QPointF(graph.left(), y), QPointF(graph.right(), y));
        }
    }

    if (history.isEmpty()) {
        p.setPen(QColor(150, 160, 172));
        p.drawText(graph, Qt::AlignCenter, QStringLiteral("采样中..."));
    } else {
        const int n = history.size();
        const int capacity = std::max(2, frameRateMonitor_.historyCapacity());
        const qreal step = graph.width() / static_cast<qreal>(capacity - 1);
        auto pointAt = [&](int index) {
            const qreal x = graph.right() - static_cast<qreal>(n - 1 - index) * step;
            const double v = std::clamp(static_cast<double>(history.at(index)), 0.0, scaleMax);
            const qreal y = graph.bottom() - (v / scaleMax) * graph.height();
            return QPointF(x, y);
        };
        QPainterPath curve;
        curve.moveTo(pointAt(0));
        for (int i = 1; i < n; ++i) {
            curve.lineTo(pointAt(i));
        }
        // 曲线下方半透明填充
        QPainterPath area = curve;
        area.lineTo(pointAt(n - 1).x(), graph.bottom());
        area.lineTo(pointAt(0).x(), graph.bottom());
        area.closeSubpath();
        p.save();
        p.setClipRect(graph.adjusted(-1.0, -1.0, 1.0, 1.0));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 52));
        p.drawPath(area);
        QPen curvePen(accent, 1.6);
        curvePen.setJoinStyle(Qt::RoundJoin);
        curvePen.setCapStyle(Qt::RoundCap);
        p.setPen(curvePen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(curve);
        p.restore();
    }
}

void MapWidget::drawScaleLineHud()
{
    if (!scaleLineEnabled_ || !map_) {
        return;
    }
    ScaleLineControl* scale = nullptr;
    for (const auto& control : map_->controls()) {
        if (auto* s = dynamic_cast<ScaleLineControl*>(control.get())) {
            if (s->visible()) {
                scale = s;
                break;
            }
        }
    }
    if (!scale) {
        return;
    }
    const ScaleLineResult result = scale->compute(*map_->view());
    if (!(result.widthPx > 1.0)) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double x = 12.0;
    const double y = height() - 18.0;
    p.setPen(QPen(QColor(20, 20, 20, 220), 2.0));
    p.drawLine(QPointF(x, y), QPointF(x + result.widthPx, y));
    p.drawLine(QPointF(x, y - 5.0), QPointF(x, y + 3.0));
    p.drawLine(QPointF(x + result.widthPx, y - 5.0), QPointF(x + result.widthPx, y + 3.0));
    p.drawText(QPointF(x, y - 8.0), result.label);
    p.end();
}

void MapWidget::mousePressEvent(QMouseEvent* event)
{
    stopAnimations();
    lastMouse_ = mousePos(event);
    if (dispatchInteractionsPointerDown(lastMouse_, event->button(), event->modifiers())) {
        update();
        return;
    }
    const bool orbitGesture = (event->button() == Qt::RightButton)
        || (event->button() == Qt::MiddleButton)
        || (event->button() == Qt::LeftButton
            && (event->modifiers().testFlag(Qt::ShiftModifier)
                || event->modifiers().testFlag(Qt::AltModifier)));
    if (orbitGesture) {
        rotating_ = true;
        dragging_ = false;
        return;
    }

    if (viewMode() == ViewMode::Mode3D && renderer_.starFieldInteractive()
        && event->button() == Qt::LeftButton) {
        QString cName, cInfo;
        const QString cid =
            renderer_.pickCelestialObject(lastMouse_.x(), lastMouse_.y(), size(), &cName, &cInfo);
        if (!cid.isEmpty()) {
            renderer_.setHoveredCelestialId(cid);
            emit celestialClicked(cid, cName, cInfo);
            update();
            return;
        }
    }

    dragging_ = true;
    rotating_ = false;
    inertiaVelX_ = 0.0;
    inertiaVelY_ = 0.0;
    dragTimer_.restart();
    // 锁定当前相机平面，拖动过程中 screenToGround 使用同一高度。
    dragGroundZ_ = cameraElevation_;
    const Coordinate g = camera_.screenToGround(lastMouse_.x(), lastMouse_.y(), cameraElevation_);
    const Coordinate ll =
        proj::transform(g, map_->view()->projectionCode(), QStringLiteral("EPSG:4326"));
    const float elev = sampleElevation(ll.x, ll.y);
    emit mapClicked(ll.x, ll.y, elev);

    const render::Ray ray = camera_.screenToRay(lastMouse_.x(), lastMouse_.y());
    const QString modelId = renderer_.pickModel(ray);
    if (!modelId.isEmpty()) {
        emit modelClicked(modelId);
    }

    // 命中要素：按样式符号半径与几何最近点统一拾取（点/线/面）。
    const QVector<std::shared_ptr<Feature>> hits = map_->getFeaturesAtPixel(lastMouse_, 6.0);
    if (!hits.isEmpty() && hits.first()) {
        emit featureClicked(hits.first()->id());
    }
}

void MapWidget::mouseMoveEvent(QMouseEvent* event)
{
    const QPointF p = mousePos(event);
    const bool interactionConsumed = dispatchInteractionsPointerMove(p, event->modifiers());
    if (interactionConsumed || hasActiveDrawPreview()) {
        update();
    }
    if (rotating_) {
        const double dx = p.x() - lastMouse_.x();
        const double dy = p.y() - lastMouse_.y();
        const double refSpan = std::max(200.0, static_cast<double>(std::min(width(), height())));
        const double degPerPx = 90.0 / refSpan;
        setRotationDeg(rotationDeg() - dx * degPerPx);
        setPitchDeg(pitchDeg() - dy * degPerPx);
        lastMouse_ = p;
        return;
    }
    if (dragging_) {
        bool okA = false;
        bool okB = false;
        const Coordinate a =
            camera_.screenToGround(lastMouse_.x(), lastMouse_.y(), dragGroundZ_, &okA);
        const Coordinate b = camera_.screenToGround(p.x(), p.y(), dragGroundZ_, &okB);
        if (!okA || !okB) {
            // 跨越地平线或打到天空时跳过平移，并清掉惯性，避免地图瞬移。
            inertiaVelX_ = 0.0;
            inertiaVelY_ = 0.0;
            lastMouse_ = p;
            dragTimer_.restart();
        } else {
            const double dx = a.x - b.x;
            const double dy = a.y - b.y;
            Coordinate c = map_->view()->center();
            c.x += dx;
            c.y += dy;
            map_->view()->setCenter(c);

            const qint64 elapsedMs = dragTimer_.restart();
            if (elapsedMs > 0) {
                const double dt = std::max(0.004, elapsedMs / 1000.0);
                const double instVx = dx / dt;
                const double instVy = dy / dt;
                inertiaVelX_ = inertiaVelX_ * 0.4 + instVx * 0.6;
                inertiaVelY_ = inertiaVelY_ * 0.4 + instVy * 0.6;
            }
            lastMouse_ = p;
        }
    } else if (viewMode() == ViewMode::Mode3D && renderer_.starFieldInteractive()) {
        QString cName, cInfo;
        const QString cid = renderer_.pickCelestialObject(p.x(), p.y(), size(), &cName, &cInfo);
        if (cid != renderer_.hoveredCelestialId()) {
            renderer_.setHoveredCelestialId(cid);
            if (!cid.isEmpty()) {
                setCursor(Qt::PointingHandCursor);
            } else {
                unsetCursor();
            }
            emit celestialHovered(cid, cName, cInfo);
            update();
        }
    }
    const Coordinate g = camera_.screenToGround(p.x(), p.y(), cameraElevation_);
    const Coordinate ll =
        proj::transform(g, map_->view()->projectionCode(), QStringLiteral("EPSG:4326"));
    emit cursorGeoMoved(ll.x, ll.y, sampleElevation(ll.x, ll.y));
}

void MapWidget::mouseReleaseEvent(QMouseEvent* event)
{
    dispatchInteractionsPointerUp(mousePos(event), event->button(), event->modifiers());
    if (rotating_) {
        rotating_ = false;
        return;
    }
    if (dragging_ && inertiaEnabled_ && dragTimer_.isValid() && dragTimer_.elapsed() < 120) {
        const double speed = std::hypot(inertiaVelX_, inertiaVelY_);
        const double minSpeed = 5.0 * map_->view()->resolution();
        if (speed > minSpeed) {
            inertiaActive_ = true;
            ensureAnimTimerRunning();
        }
    }
    dragging_ = false;
    update();
}

void MapWidget::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (!map_) {
        return;
    }
    const QPointF p = mousePos(event);
    bool handled = false;
    for (const auto& interaction : map_->interactions()) {
        if (interaction && interaction->active()
            && interaction->handleDoubleClick(p, event->button(), event->modifiers())) {
            handled = true;
        }
    }
    if (handled) {
        update();
    }
}

void MapWidget::keyPressEvent(QKeyEvent* event)
{
    if (map_ && event) {
        for (const auto& interaction : map_->interactions()) {
            if (interaction && interaction->active()
                && interaction->handleKey(event->key(), event->modifiers())) {
                event->accept();
                update();
                return;
            }
        }
    }
    QOpenGLWidget::keyPressEvent(event);
}

void MapWidget::wheelEvent(QWheelEvent* event)
{
    stopAnimations();
    const int angleY = event->angleDelta().y();
    if (angleY == 0) {
        return;
    }
    // Proportional zoom: smooth for high-res trackpads and gentle for discrete wheel notches.
    const double steps = static_cast<double>(angleY) / 120.0;
    const double delta = std::clamp(steps * 0.15, -0.25, 0.25);
    setZoom(zoom() + delta);
}

} // namespace qt
} // namespace maplite
