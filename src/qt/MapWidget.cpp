#include "maplite/qt/MapWidget.h"
#include "maplite/qt/MapControls.h"

#include "maplite/control/Control.h"
#include "maplite/core/Ecef.h"
#include "maplite/core/Projection.h"
#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/format/VectorFormats.h"
#include "maplite/format/WktFormat.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/render/HeatmapRenderer.h"
#include "maplite/render/WindFieldRenderer.h"
#include "maplite/render/GpuPointRenderer.h"
#include "maplite/style/LabelDeclutter.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/ModelLoader.h"
#include "maplite/source/TerrainSource.h"
#include "maplite/source/Tiles3D/Tile3DSource.h"
#include "maplite/source/Tiles3D/Tileset.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/ImageTileSource.h"
#include "maplite/source/CanvasTileSource.h"
#include "maplite/source/TileWMSSource.h"

#include <QBrush>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPageSize>
#include <QPdfWriter>
#include <QOpenGLFramebufferObject>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QToolButton>
#include <QGridLayout>
#include <QResizeEvent>
#include <QPen>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSurfaceFormat>
#include <QWindow>
#include <QUrl>
#include <QUrlQuery>
#include <QWheelEvent>
#include <algorithm>
#include <functional>
#include <cmath>

namespace maplite {
namespace qt {

namespace {

bool intersectGlobeEllipsoid(const QVector3D& origin, const QVector3D& dir,
                             double& lonDeg, double& latDeg)
{
    // Globe scene coordinates are ECEF / kWgs84A. Solve the ellipsoid quadratic:
    // x^2 + y^2 + z^2 / (1-f)^2 = 1.
    const double f = proj::kWgs84F;
    const double b = 1.0 - f;
    const double ox = origin.x(), oy = origin.y(), oz = origin.z();
    const double dx = dir.x(), dy = dir.y(), dz = dir.z();
    const double aq = dx * dx + dy * dy + (dz * dz) / (b * b);
    const double bq = 2.0 * (ox * dx + oy * dy + (oz * dz) / (b * b));
    const double cq = ox * ox + oy * oy + (oz * oz) / (b * b) - 1.0;
    const double disc = bq * bq - 4.0 * aq * cq;
    if (disc < 0.0 || std::abs(aq) < 1e-18) {
        return false;
    }
    const double sq = std::sqrt(disc);
    double t = (-bq - sq) / (2.0 * aq);
    if (t <= 0.0) {
        t = (-bq + sq) / (2.0 * aq);
    }
    if (t <= 0.0) {
        return false;
    }
    const proj::Vec3d ecef{(ox + dx * t) * proj::kWgs84A,
                           (oy + dy * t) * proj::kWgs84A,
                           (oz + dz * t) * proj::kWgs84A};
    double h = 0.0;
    proj::geodeticFromEcef(ecef, lonDeg, latDeg, h);
    return true;
}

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


void collectTileLayerConfigs(const std::shared_ptr<layer::BaseLayer>& base,
                             bool parentVisible, double parentOpacity,
                             QVector<render::MapRenderer::TileLayerConfig>& out)
{
    if (!base) {
        return;
    }
    const bool visible = parentVisible && base->visible();
    const double opacity = parentOpacity * std::clamp(base->opacity(), 0.0, 1.0);
    if (auto group = std::dynamic_pointer_cast<layer::LayerGroup>(base)) {
        for (const auto& child : group->layers()) {
            collectTileLayerConfigs(child, visible, opacity, out);
        }
        return;
    }
    if (auto tile = std::dynamic_pointer_cast<layer::TileLayer>(base)) {
        if (!visible || !tile->tileSource() || opacity <= 0.0) {
            return;
        }
        render::MapRenderer::TileLayerConfig cfg;
        cfg.id = tile->id();
        cfg.source = tile->tileSource();
        cfg.opacity = opacity;
        cfg.minZoom = tile->minZoom();
        cfg.maxZoom = tile->maxZoom();
        cfg.zIndex = tile->zIndex();
        cfg.viewportClip = tile->viewportClip();
        cfg.extentLimit = tile->extentLimit();
        cfg.tileGrid = tile->tileSource()->tileGrid();
        cfg.projectionCode = tile->tileSource()->projectionCode();
        out.push_back(cfg);
    }
}

} // namespace

class ControlHost {
public:
    explicit ControlHost(MapWidget* owner)
        : owner_(owner)
    {
        for (int i = 0; i < 4; ++i) {
            auto* dock = new QWidget(owner_);
            dock->setObjectName(QStringLiteral("mlqt-control-dock-%1").arg(i));
            dock->setAttribute(Qt::WA_TranslucentBackground, true);
            dock->setAutoFillBackground(false);
            auto* layout = new QGridLayout(dock);
            layout->setContentsMargins(0, 0, 0, 0);
            layout->setSpacing(6);
            layout->setSizeConstraint(QLayout::SetFixedSize);
            dock->hide();
            docks_.append(dock);
        }
    }
    ~ControlHost() = default;

    int margin() const { return margin_; }
    void setMargin(int px)
    {
        margin_ = std::max(0, px);
        layout();
    }

    bool contains(QWidget* w) const { return widgetPos_.contains(w); }

    bool add(QWidget* widget, ControlPosition position, const QString& id)
    {
        if (!widget || widgetPos_.contains(widget)) {
            return false;
        }
        if (!id.isEmpty() && ids_.contains(id)) {
            return false;
        }
        const int idx = dockIndex(position);
        QWidget* dock = docks_.at(idx);
        widget->setParent(dock);
        if (widget->accessibleName().isEmpty()) {
            if (!widget->toolTip().isEmpty()) {
                widget->setAccessibleName(widget->toolTip());
            } else if (!id.isEmpty()) {
                widget->setAccessibleName(id);
            }
        }
        if (auto* grid = qobject_cast<QGridLayout*>(dock->layout())) {
            grid->addWidget(widget, 0, 0);
        }
        widgetPos_.insert(widget, idx);
        if (!id.isEmpty()) {
            ids_.insert(id, widget);
        }
        widgets_.append(widget);
        widget->show();
        dock->show();
        layout();
        return true;
    }

    bool remove(QWidget* widget)
    {
        if (!widget || !widgetPos_.contains(widget)) {
            return false;
        }
        const int idx = widgetPos_.take(widget);
        widgets_.removeAll(widget);
        for (auto it = ids_.begin(); it != ids_.end();) {
            if (it.value() == widget) {
                it = ids_.erase(it);
            } else {
                ++it;
            }
        }
        QWidget* dock = docks_.at(idx);
        if (dock && dock->layout()) {
            dock->layout()->removeWidget(widget);
        }
        widget->hide();
        widget->setParent(nullptr);
        updateDock(idx);
        layout();
        return true;
    }

    QWidget* byId(const QString& id) const { return ids_.value(id, nullptr); }
    QVector<QWidget*> widgets() const { return widgets_; }

    void layout()
    {
        if (!owner_) {
            return;
        }
        const int w = owner_->width();
        const int h = owner_->height();
        for (int i = 0; i < docks_.size(); ++i) {
            updateDock(i);
            QWidget* dock = docks_.at(i);
            if (!dock || dock->isHidden()) {
                continue;
            }
            const QSize s = dock->sizeHint().expandedTo(dock->minimumSizeHint());
            dock->resize(s);
            int x = margin_;
            int y = margin_;
            if (i == 1 || i == 3) { // right
                x = std::max(margin_, w - margin_ - s.width());
            }
            if (i == 2 || i == 3) { // bottom
                y = std::max(margin_, h - margin_ - s.height());
            }
            dock->move(x, y);
            dock->raise();
        }
    }

private:
    static int dockIndex(ControlPosition pos)
    {
        switch (pos) {
        case ControlPosition::TopLeft: return 0;
        case ControlPosition::TopRight: return 1;
        case ControlPosition::BottomLeft: return 2;
        case ControlPosition::BottomRight: return 3;
        }
        return 0;
    }

    void updateDock(int idx)
    {
        QWidget* dock = docks_.at(idx);
        if (!dock) {
            return;
        }
        bool hasWidget = false;
        for (QWidget* w : widgets_) {
            if (widgetPos_.value(w, -1) == idx) {
                hasWidget = true;
                break;
            }
        }
        if (!hasWidget) {
            dock->hide();
        } else {
            dock->show();
        }
    }

    MapWidget* owner_ = nullptr;
    int margin_ = 12;
    QVector<QWidget*> docks_;
    QVector<QWidget*> widgets_;
    QHash<QWidget*, int> widgetPos_;
    QHash<QString, QWidget*> ids_;
};

MapWidget::MapWidget(QWidget* parent)
    : QOpenGLWidget(parent)
{
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setSwapInterval(1);
    setFormat(fmt);
    setContextMenuPolicy(Qt::PreventContextMenu);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAcceptDrops(true);
    setAccessibleName(QStringLiteral("MapLiteQt 地图视图"));
    setAccessibleDescription(QStringLiteral("使用方向键平移、加减键缩放；Tab 可切换至地图控件"));

    map_ = new Map(this);
    controlHost_ = new ControlHost(this);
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

    connect(map_->view(), &View::viewChanged, this, &MapWidget::requestRender);
    connect(map_->view(), &View::viewChanged, this, &MapWidget::updateOverlayWidgets);
    connect(map_->view(), &View::viewChanged, this, &MapWidget::viewChanged);
    connect(map_->view(), &View::modeChanged, this, &MapWidget::modeChanged);
    connect(map_, &Map::renderRequest, this, &MapWidget::requestRender);
    connect(map_, &Map::overlaysChanged, this, &MapWidget::updateOverlayWidgets);
    connect(map_, &Map::overlayAdded, this, [this](const QString&) { updateOverlayWidgets(); });
    connect(map_, &Map::overlayRemoved, this, [this](const QString&) { updateOverlayWidgets(); });
    watchTileSource(baseMap_);

    // 统一帧调度：单次 PreciseTimer 对齐显示刷新周期，避免事件洪峰驱动突发重绘。
    frameCadenceClock_.start();
    frameTimer_.setSingleShot(true);
    frameTimer_.setTimerType(Qt::PreciseTimer);
    connect(&frameTimer_, &QTimer::timeout, this, &MapWidget::onFrameTimer);

    motionSettleTimer_.setSingleShot(true);
    motionSettleTimer_.setTimerType(Qt::PreciseTimer);
    connect(&motionSettleTimer_, &QTimer::timeout, this, &MapWidget::onMotionSettled);

    animTimer_.setInterval(16);
    animTimer_.setTimerType(Qt::PreciseTimer);
    connect(&animTimer_, &QTimer::timeout, this, &MapWidget::onAnimationTick);
    terrainRepaintTimer_.setSingleShot(true);
    terrainRepaintTimer_.setInterval(60);
    terrainRepaintTimer_.setTimerType(Qt::PreciseTimer);
    connect(&terrainRepaintTimer_, &QTimer::timeout, this, &MapWidget::requestRender);
    lastEffectivePixelRatio_ = effectivePixelRatio();
    frameClock_.start();
    applyDisplayOptions();
}

MapWidget::~MapWidget()
{
    if (magnifierTimer_) {
        magnifierTimer_->stop();
    }
    overlayWidgets_.clear();
    if (controlHost_) {
        delete controlHost_;
        controlHost_ = nullptr;
    }
    // 先断开所有瓦片源信号：QObject 子对象在基类析构阶段销毁，届时派生成员已不可用。
    for (const source::TileSource* raw : watchedTileSources_) {
        if (auto* src = const_cast<source::TileSource*>(raw)) {
            QObject::disconnect(src, nullptr, this, nullptr);
        }
    }
    watchedTileSources_.clear();
    makeCurrent();
    renderer_.release();
    doneCurrent();
}

double MapWidget::currentRefreshRate() const
{
    QScreen* scr = nullptr;
    if (QWindow* w = const_cast<MapWidget*>(this)->windowHandle()) {
        scr = w->screen();
    }
    if (!scr) {
        scr = QGuiApplication::primaryScreen();
    }
    if (!scr) {
        return 60.0;
    }
    const double rate = scr->refreshRate();
    if (!std::isfinite(rate) || rate < 20.0 || rate > 360.0) {
        return 60.0;
    }
    return rate;
}

void MapWidget::updateFrameInterval()
{
    const double rate = currentRefreshRate();
    frameIntervalNs_ = std::max<qint64>(1, static_cast<qint64>(std::llround(1e9 / rate)));
    if (animTimer_.isActive()) {
        animTimer_.setInterval(
            std::clamp(static_cast<int>(std::lround(1000.0 / rate)), 4, 33));
    }
}

void MapWidget::requestRender()
{
    framePending_ = true;
    if (!painting_) {
        scheduleFrame();
    }
}

void MapWidget::scheduleFrame()
{
    if (frameScheduled_ || !framePending_) {
        return;
    }
    qint64 delayNs = 0;
    if (lastFrameStartNs_ >= 0) {
        const qint64 now = frameCadenceClock_.nsecsElapsed();
        const qint64 next = lastFrameStartNs_ + frameIntervalNs_;
        if (next > now) {
            delayNs = next - now;
        }
        // 长时间空闲后的首帧立即绘制，不按旧节拍等待。
        if (delayNs > frameIntervalNs_ * 2) {
            delayNs = 0;
        }
    }
    frameScheduled_ = true;
    const int delayMs = static_cast<int>((delayNs + 999999) / 1000000);
    frameTimer_.start(std::max(0, delayMs));
}

void MapWidget::onFrameTimer()
{
    frameScheduled_ = false;
    if (!framePending_) {
        return;
    }
    framePending_ = false;
    update();
}

void MapWidget::markMotion()
{
    if (!motionActive_) {
        motionActive_ = true;
        renderer_.setMotionActive(true);
    }
    motionSettleTimer_.start(kMotionSettleMs);
}

void MapWidget::onMotionSettled()
{
    if (!motionActive_) {
        return;
    }
    motionActive_ = false;
    renderer_.setMotionActive(false);
    // 停手后补一帧以恢复完整质量（标签/淡入/地形/矢量网格按需重建）。
    requestRender();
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
    markMotion();
    map_->view()->setZoom(z);
}

double MapWidget::rotationDeg() const
{
    return map_->view()->rotation() * 180.0 / proj::kPi;
}

void MapWidget::setRotationDeg(double deg)
{
    markMotion();
    map_->view()->setRotation(deg * proj::kPi / 180.0);
}

double MapWidget::pitchDeg() const
{
    return map_->view()->pitch();
}

void MapWidget::setPitchDeg(double deg)
{
    markMotion();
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
    requestRender();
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
    requestRender();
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
    requestRender();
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
    requestRender();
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
    QSet<source::TileSource*> sources;
    if (baseMap_) {
        sources.insert(baseMap_);
    }
    for (const auto& cfg : tileLayerConfigs()) {
        if (cfg.source) {
            sources.insert(cfg.source);
        }
    }
    for (source::TileSource* src : sources) {
        src->setPixelRatio(pr);
        src->setLabelScale(user);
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
        if (!motionActive_) {
            render::VectorStyleRenderer::paintSymbols(p, *map_, camera_, symbolElevation);
        }
    } else {
        render::VectorStyleRenderer::paint(p, *map_, camera_);
    }
    render::HeatmapRenderer::paintLayers(p, *map_, camera_, size());
    render::WindFieldRenderer::paintLayers(p, *map_, camera_, size());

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

    // 测量交互预览（REQ-INT-05）：草图 + 顶点句柄 + 结果文本。
    for (const auto& interaction : map_->interactions()) {
        auto* measure = dynamic_cast<MeasureInteraction*>(interaction.get());
        if (!measure || !measure->active() || !measure->isMeasuring()) {
            continue;
        }
        const style::Style& sketchStyle = measure->sketchStyle();
        if (measure->sketch()) {
            render::VectorStyleRenderer::paintGeometry(p, sketchStyle, *measure->sketch(), ctx);
        }
        style::CircleStyle handle;
        if (sketchStyle.circle) {
            handle = *sketchStyle.circle;
        } else {
            handle.radius = 4.5f;
            handle.fill = style::Fill{QColor(255, 255, 255, 245)};
            handle.stroke = style::Stroke{QColor(245, 124, 0, 255), 2.0f};
        }
        QPointF labelAnchor;
        bool hasAnchor = false;
        for (const Coordinate& v : measure->vertices()) {
            QPointF pt;
            if (project(v, &pt)) {
                paintRubberHandle(p, pt, handle);
                labelAnchor = pt;
                hasAnchor = true;
            }
        }
        if (measure->cursor().isFinite()) {
            QPointF cp;
            if (project(measure->cursor(), &cp)) {
                paintRubberHandle(p, cp, handle);
                labelAnchor = cp;
                hasAnchor = true;
            }
        }
        if (hasAnchor && measure->hasResult() && !measure->resultText().isEmpty()) {
            QFont font;
            font.setPixelSize(13);
            font.setBold(true);
            const QFontMetricsF fm(font);
            const QRectF textRect = fm.boundingRect(measure->resultText());
            const QRectF bg(labelAnchor.x() + 12.0, labelAnchor.y() - 30.0,
                            textRect.width() + 12.0, textRect.height() + 6.0);
            p.save();
            p.setPen(QPen(QColor(230, 120, 0, 230), 1.5));
            p.setBrush(QColor(255, 255, 255, 235));
            p.drawRoundedRect(bg, 4.0, 4.0);
            p.setFont(font);
            p.setPen(QColor(60, 40, 10));
            p.drawText(bg, Qt::AlignCenter, measure->resultText());
            p.restore();
        }
    }

    // 顶点修改句柄预览（REQ-INT-02）：激活 ModifyInteraction 时在可编辑顶点、边中点与圆心绘制拖拽句柄。
    for (const auto& interaction : map_->interactions()) {
        auto* modify = dynamic_cast<ModifyInteraction*>(interaction.get());
        if (!modify || !modify->active() || !modify->source()) {
            continue;
        }
        const bool isDragging = modify->isDragging();
        const QString activeId = isDragging ? modify->activeFeatureId() : QString();
        const int activeRing = isDragging ? modify->activeRingIndex() : -1;
        const int activePoint = isDragging ? modify->activePointIndex() : -1;
        p.save();
        for (const auto& f : modify->source()->features()) {
            if (!f || !f->geometry()) {
                continue;
            }
            const bool isFeatureActive = !activeId.isEmpty() && f->id() == activeId;
            const auto drawMidHandle = [&](const Coordinate& a, const Coordinate& b) {
                const Coordinate mid((a.x + b.x) * 0.5, (a.y + b.y) * 0.5, (a.z + b.z) * 0.5);
                QPointF pt;
                if (!render::VectorStyleRenderer::projectPoint(mid, ctx.origin, ctx.mvp,
                                                                ctx.viewport, &pt)) {
                    return;
                }
                p.setPen(QPen(QColor(2, 132, 199, 175), 1.4));
                p.setBrush(QColor(224, 242, 254, 210));
                p.drawEllipse(pt, 4.0, 4.0);
                p.drawLine(pt + QPointF(-2.0, 0.0), pt + QPointF(2.0, 0.0));
                p.drawLine(pt + QPointF(0.0, -2.0), pt + QPointF(0.0, 2.0));
            };
            const auto drawHandle = [&](const Coordinate& c, int ringIdx, int ptIdx) {
                QPointF pt;
                if (!render::VectorStyleRenderer::projectPoint(c, ctx.origin, ctx.mvp,
                                                                ctx.viewport, &pt)) {
                    return;
                }
                const bool isVertexActive = isFeatureActive
                    && ringIdx == activeRing
                    && ptIdx == activePoint;
                if (isVertexActive) {
                    p.setPen(QPen(Qt::white, 2.0));
                    p.setBrush(QColor(245, 158, 11, 245));
                    p.drawEllipse(pt, 6.8, 6.8);
                } else {
                    p.setPen(QPen(QColor(2, 132, 199, 245), 2.0));
                    p.setBrush(QColor(255, 255, 255, 238));
                    p.drawEllipse(pt, 5.5, 5.5);
                }
            };
            const geom::Geometry& g = *f->geometry();
            switch (g.type()) {
            case GeometryType::Point: {
                const auto& pt = static_cast<const geom::Point&>(g);
                if (!pt.isEmpty()) {
                    drawHandle(pt.coordinate(), -1, 0);
                }
                break;
            }
            case GeometryType::LineString: {
                const auto& ls = static_cast<const geom::LineString&>(g);
                const auto& coords = ls.coordinates();
                for (int i = 0; i + 1 < coords.size(); ++i) {
                    drawMidHandle(coords.at(i), coords.at(i + 1));
                }
                for (int i = 0; i < coords.size(); ++i) {
                    drawHandle(coords.at(i), -1, i);
                }
                break;
            }
            case GeometryType::Polygon: {
                const auto& poly = static_cast<const geom::Polygon&>(g);
                const auto& rings = poly.rings();
                for (int r = 0; r < rings.size(); ++r) {
                    const auto& ring = rings.at(r);
                    for (int i = 0; i + 1 < ring.size(); ++i) {
                        drawMidHandle(ring.at(i), ring.at(i + 1));
                    }
                    const bool closed = ring.size() >= 3
                        && ring.first().distance2D(ring.last()) <= 1e-9;
                    const int count = closed ? ring.size() - 1 : ring.size();
                    for (int i = 0; i < count; ++i) {
                        const int activeIdx = (closed && i == 0 && activePoint == ring.size() - 1)
                            ? activePoint
                            : i;
                        drawHandle(ring.at(i), r, activeIdx);
                    }
                }
                break;
            }
            case GeometryType::Circle: {
                const auto& circle = static_cast<const geom::Circle&>(g);
                drawHandle(circle.center(), -1, 0);
                break;
            }
            default:
                break;
            }
        }
        p.restore();
    }

    // 框选交互预览（REQ-INT-01）。
    for (const auto& interaction : map_->interactions()) {
        auto* box = dynamic_cast<BoxSelectInteraction*>(interaction.get());
        if (!box || !box->active() || !box->isDragging()) {
            continue;
        }
        const QRectF r = box->boxRect();
        const style::Style& bs = box->boxStyle();
        QColor fillColor(33, 150, 243, 50);
        if (bs.fill) {
            fillColor = bs.fill->color;
        }
        QColor strokeColor(33, 150, 243, 230);
        double width = 1.5;
        if (bs.stroke) {
            strokeColor = bs.stroke->color;
            width = std::max(1.0, static_cast<double>(bs.stroke->width));
        }
        p.save();
        p.setPen(QPen(strokeColor, width, Qt::DashLine));
        p.setBrush(fillColor);
        p.drawRect(r);
        p.restore();
    }

    // 瓦片网格调试层（REQ-LAYER-03）。
    if (gridDebugEnabled_ && map_ && map_->view()) {
        const TileGrid grid = TileGrid::createForProjection(map_->view()->projectionCode(), 22, 256);
        const int z = std::clamp(static_cast<int>(std::lround(map_->view()->zoom())),
                                 grid.minZoom(), std::min(grid.maxZoom(), 20));
        Extent ext = map_->view()->calculateExtent(std::max(1, width()), std::max(1, height()));
        int minX = 0, maxX = -1, minY = 0, maxY = -1;
        grid.tileRangeForExtent(ext, z, minX, maxX, minY, maxY);
        const int maxIdx = (1 << z) - 1;
        minX = std::clamp(minX, 0, maxIdx);
        maxX = std::clamp(maxX, 0, maxIdx);
        minY = std::clamp(minY, 0, maxIdx);
        maxY = std::clamp(maxY, 0, maxIdx);
        QFont font = p.font();
        font.setPixelSize(11);
        p.setFont(font);
        QPen pen(QColor(255, 235, 59, 220), 1.2, Qt::DashLine);
        for (int ty = minY; ty <= maxY; ++ty) {
            for (int tx = minX; tx <= maxX; ++tx) {
                const Extent te = grid.tileExtent(TileCoord{z, tx, ty});
                QPointF pts[4];
                const Coordinate corners[4] = {
                    Coordinate(te.minX, te.maxY), Coordinate(te.maxX, te.maxY),
                    Coordinate(te.maxX, te.minY), Coordinate(te.minX, te.minY)};
                bool ok = true;
                for (int i = 0; i < 4; ++i) {
                    if (!render::VectorStyleRenderer::projectPoint(corners[i], ctx.origin,
                                                                    ctx.mvp, ctx.viewport, &pts[i])) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) continue;
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                QPolygonF quad;
                quad << pts[0] << pts[1] << pts[2] << pts[3];
                p.drawPolygon(quad);
                p.setPen(QColor(255, 235, 59, 240));
                p.drawText((pts[0] + pts[2]) * 0.5, QStringLiteral("%1/%2/%3").arg(z).arg(tx).arg(ty));
            }
        }
    }

    // 自定义图层渲染回调（REQ-LAYER-03）。
    if (!customLayerRenderers_.isEmpty() && map_ && map_->view()
        && map_->view()->mode() == ViewMode::Mode2D) {
        for (auto it = customLayerRenderers_.cbegin(); it != customLayerRenderers_.cend(); ++it) {
            if (it.value()) {
                it.value()(p, size(), camera_);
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
        auto* measure = dynamic_cast<MeasureInteraction*>(interaction.get());
        if (measure && measure->active() && (measure->isMeasuring() || measure->hasResult())) {
            return true;
        }
        auto* box = dynamic_cast<BoxSelectInteraction*>(interaction.get());
        if (box && box->active() && box->isDragging()) {
            return true;
        }
        auto* modify = dynamic_cast<ModifyInteraction*>(interaction.get());
        if (modify && modify->active() && modify->source() && modify->source()->count() > 0) {
            return true;
        }
    }
    return false;
}

void MapWidget::drawScreenLabels()
{
    QVector<render::MapRenderer::ScreenLabel> labels = renderer_.takeScreenLabels();
    if (motionActive_ || labels.isEmpty()) {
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

    maplite::style::LabelDeclutterer declutter;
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
        if (!declutter.tryAdd(box, label.priority, label.text)) {
            continue;
        }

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
    markMotion();
    setZoom(zoom() + 1.0);
}

void MapWidget::zoomOut()
{
    markMotion();
    setZoom(zoom() - 1.0);
}

bool MapWidget::starFieldEnabled() const
{
    return renderer_.starFieldEnabled();
}

void MapWidget::setStarFieldEnabled(bool enabled)
{
    renderer_.setStarFieldEnabled(enabled);
    requestRender();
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
    requestRender();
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
            requestRender();
        }
    }
}

void MapWidget::stopAnimations()
{
    if (map_ && map_->view()) {
        map_->view()->cancelAnimation();
    }
    const bool wasInertia = inertiaActive_;
    inertiaActive_ = false;
    inertiaVelX_ = 0.0;
    inertiaVelY_ = 0.0;
    flyActive_ = false;
    animTimer_.stop();
    if (wasInertia) {
        requestRender();
    }
}

void MapWidget::ensureAnimTimerRunning()
{
    updateFrameInterval();
    if (!animTimer_.isActive()) {
        animTickTimer_.restart();
        animTimer_.setInterval(
            std::clamp(static_cast<int>(std::lround(1000.0 / currentRefreshRate())), 4, 33));
        animTimer_.start();
    }
}

void MapWidget::onAnimationTick()
{
    markMotion();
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
            requestRender();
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
    markMotion();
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
    requestRender();
}

void MapWidget::setProjectionCode(const QString& code)
{
    map_->view()->setProjection(code);
    requestRender();
}

void MapWidget::clearTerrain()
{
    onlineTerrainEnabled_ = false;
    if (onlineTerrain_) {
        onlineTerrain_->setEnabled(false);
    }
    terrain_.reset();
    renderer_.setTerrainSource(nullptr);
    if (auto layer = map_->terrainLayer()) {
        layer->setTerrainSource(nullptr);
    }
    emit onlineTerrainChanged(false);
    requestRender();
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
    requestRender();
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
    requestRender();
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
        requestRender();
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
    requestRender();
    return true;
}

bool MapWidget::removeModel(const QString& id)
{
    if (id.isEmpty()) {
        return false;
    }
    auto layer = map_->model3DLayer();
    if (!layer || !layer->removeInstance(id)) {
        return false;
    }
    renderer_.removeModel(id);
    requestRender();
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
    requestRender();
    return true;
}

bool MapWidget::load3DTiles(const QString& urlOrLocalPath, double anchorLon, double anchorLat,
                            const QHash<QString, QString>& headers)
{
    const QString trimmed = urlOrLocalPath.trimmed();
    if (trimmed.isEmpty()) {
        return false;
    }
    auto* source = new source::Tile3DSource(this);
    source->setCacheDirectory(baseMap_ ? baseMap_->cacheDirectory() : QString());
    source->setDiskCacheEnabled(baseMap_ ? baseMap_->diskCacheEnabled() : true);
    source->setHeaders(headers);

    QString name;
    const bool isRemote = trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive);
    if (!isRemote) {
        QString localPath = trimmed;
        if (localPath.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
            localPath = QUrl(localPath).toLocalFile();
        }
        QFileInfo fi(localPath);
        if (fi.isDir()) {
            fi = QFileInfo(QDir(localPath).filePath(QStringLiteral("tileset.json")));
        }
        if (!fi.exists() || !fi.isFile()) {
            delete source;
            emit tiles3DLoadFailed(QStringLiteral("3D Tiles file not found: %1").arg(localPath));
            return false;
        }
        source->setLocalPath(fi.absoluteFilePath());
        name = fi.fileName();
    } else {
        source->setUrl(trimmed);
        name = QUrl(trimmed).fileName();
        if (name.isEmpty()) name = QStringLiteral("3D Tiles");
    }

    auto layer = std::make_shared<layer::Tile3DLayer>();
    layer->setId(QStringLiteral("tiles3d-%1").arg(++tile3DLayerCounter_));
    layer->setName(name);
    layer->setZIndex(15);
    layer->setSource(source);
    if (!qIsNaN(anchorLon) && !qIsNaN(anchorLat)) {
        const float elev = sampleElevation(anchorLon, anchorLat);
        layer->setAnchor(anchorLon, anchorLat,
                         static_cast<double>(elev) * verticalExaggeration_);
    }

    connect(source, &source::Tile3DSource::tilesetLoaded, this,
            [this, layer, source](int nodeCount) {
                if (!layer->hasAnchor() && source->tileset()) {
                    double lon = 0.0, lat = 0.0, h = 0.0;
                    if (source::tilesetRootCenterWgs84(*source->tileset(), lon, lat, h)) {
                        const float elev = sampleElevation(lon, lat);
                        layer->setAnchor(lon, lat,
                                         static_cast<double>(elev) * verticalExaggeration_);
                    }
                }
                emit tiles3DLoaded(source->url(), nodeCount);
                requestRender();
            });
    connect(source, &source::Tile3DSource::tilesetLoadFailed, this,
            [this](const QString& error) {
                emit tiles3DLoadFailed(error);
                requestRender();
            });
    connect(source, &source::Tile3DSource::tileContentReady, this,
            [this](const QString&) { requestRender(); });
    connect(source, &source::Tile3DSource::tileRetryRequested, this,
            [this]() { requestRender(); });

    map_->addLayer(layer);
    source->load();
    requestRender();
    return true;
}

void MapWidget::clear3DTiles()
{
    const auto layers = map_->tile3DLayers();
    for (const auto& layer : layers) {
        if (!layer) continue;
        if (auto* src = layer->source()) {
            src->clear();
            retiredTile3DSources_.push_back(src);
            layer->setSource(nullptr);
        }
        map_->removeLayer(layer->id());
    }
    requestRender();
}

source::Tile3DSource* MapWidget::tile3DSource() const
{
    if (auto layer = map_ ? map_->tile3DLayer() : nullptr) {
        return layer->source();
    }
    return nullptr;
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

QVector<render::MapRenderer::TileLayerConfig> MapWidget::tileLayerConfigs() const
{
    QVector<render::MapRenderer::TileLayerConfig> out;
    if (!map_) {
        return out;
    }
    for (const auto& layer : map_->layersByZIndex()) {
        collectTileLayerConfigs(layer, true, 1.0, out);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const render::MapRenderer::TileLayerConfig& a,
                        const render::MapRenderer::TileLayerConfig& b) {
                         return a.zIndex < b.zIndex;
                     });
    return out;
}

void MapWidget::watchTileSource(source::TileSource* source)
{
    if (!source || watchedTileSources_.contains(source)) {
        return;
    }
    watchedTileSources_.insert(source);
    connect(source, &source::TileSource::sourceChanged, this, [this]() {
        tileTexturesDirty_ = true;
        pendingTileTextures_.clear();
        requestRender();
    });
    connect(source, &source::TileSource::renderOptionsChanged, this, [this]() {
        // 像素比/字号变化后旧纹理与位图缓存全部失效。
        tileTexturesDirty_ = true;
        pendingTileTextures_.clear();
        requestRender();
    });
    connect(source, &source::TileSource::tileReady, this,
            [this, source](TileCoord coord, QImage img) {
                enqueueTileTexture(source, coord, img);
            });
    // 失败瓦片退避冷却结束后重绘，让渲染器对仍在视野内的占位瓦片重新发起请求。
    connect(source, &source::TileSource::tileRetryRequested, this, &MapWidget::requestRender);
    connect(source, &QObject::destroyed, this, [this, source]() {
        watchedTileSources_.remove(source);
    });
}

QString MapWidget::tileLayerIdForSource(const source::TileSource* source) const
{
    if (!source) {
        return QString();
    }
    const auto configs = tileLayerConfigs();
    for (const auto& cfg : configs) {
        if (cfg.source == source) {
            return cfg.id;
        }
    }
    return QString();
}

void MapWidget::enqueueTileTexture(source::TileSource* source, const TileCoord& coord,
                                   const QImage& image)
{
    const QString layerId = tileLayerIdForSource(source);
    // 当前渲染层级已知且与到达瓦片不一致：这是缩放/飞行途中残留的旧层级瓦片，
    // 不再占用上传预算（数据源内存缓存仍保留，回到该层级时按需取用）。
    const int currentZ = renderer_.layerTileZoom(layerId);
    if (currentZ >= 0 && coord.z != currentZ) {
        return;
    }
    const QString key = layerId + QLatin1Char('/')
        + QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
    pendingTileTextures_.insert(
        key, PendingTile{layerId, key, coord, image, ++pendingTileSeq_});
    requestRender();
}

void MapWidget::syncRendererSources()
{
    const auto configs = tileLayerConfigs();
    renderer_.setTileLayers(configs);
    for (const auto& cfg : configs) {
        watchTileSource(cfg.source);
    }
    if (baseMap_) {
        watchTileSource(baseMap_);
    }
    renderer_.setTerrainSource(terrain_);
    renderer_.setVerticalExaggeration(verticalExaggeration_);
    if (auto t = map_->terrainLayer()) {
        renderer_.setTerrainRenderMode(t->renderMode());
    }
    QVector<render::Tile3DLayerConfig> tile3dConfigs;
    if (map_) {
        const auto layers = map_->tile3DLayers();
        for (const auto& layer : layers) {
            if (!layer || !layer->source()) {
                continue;
            }
            render::Tile3DLayerConfig cfg;
            cfg.layerId = layer->id();
            cfg.source = layer->source();
            cfg.visible = layer->visible();
            cfg.opacity = layer->opacity();
            if (viewMode() == ViewMode::Mode3D || layer->useGlobePlacement()) {
                cfg.placement = source::Tile3DPlacement::globe();
            } else {
                double lon = layer->anchorLon();
                double lat = layer->anchorLat();
                if (!layer->hasAnchor()) {
                    lon = centerLon();
                    lat = centerLat();
                }
                cfg.placement = source::Tile3DPlacement::localEnu(lon, lat, layer->anchorHeight());
            }
            cfg.polygonOffset = layer->polygonOffsetEnabled();
            cfg.pointSize = layer->pointSize();
            cfg.maxScreenSpaceError = layer->maxScreenSpaceError();
            cfg.maxVisibleTiles = layer->maxVisibleTiles();
            cfg.memoryBudgetMB = layer->memoryBudgetMB();
            tile3dConfigs.push_back(cfg);
        }
    }
    renderer_.tile3DRenderer().setLayers(tile3dConfigs);
}

void MapWidget::initializeGL()
{
    gl_ = getGL33Functions(context());
    if (!gl_) {
        return;
    }
    gl_->initializeOpenGLFunctions();
    glReady_ = renderer_.initialize(gl_);
    updateFrameInterval();
    frameCadenceClock_.restart();
    lastFrameStartNs_ = -1;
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
            if (std::abs(targetElevation - cameraElevation_) > kElevEpsilon) {
                // 在帧调度器节拍上继续逼近，避免额外的 16ms singleShot 竞争。
                requestRender();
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
    painting_ = true;
    framePending_ = false;
    lastFrameStartNs_ = frameCadenceClock_.nsecsElapsed();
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
        // 每帧限额上传，优先当前层级瓦片；旧层级/当前图层已不必需的瓦片直接丢弃
        // （数据源内存缓存仍保留，必要时由绘制路径按需取用）。
        QVector<PendingTile> candidates;
        candidates.reserve(pendingTileTextures_.size());
        for (auto it = pendingTileTextures_.constBegin(); it != pendingTileTextures_.constEnd();
             ++it) {
            const PendingTile& tile = it.value();
            if (tile.image.isNull()) {
                continue;
            }
            const int currentZ = renderer_.layerTileZoom(tile.layerId);
            if (currentZ >= 0 && tile.coord.z != currentZ) {
                continue;
            }
            candidates.append(tile);
        }
        pendingTileTextures_.clear();
        std::sort(candidates.begin(), candidates.end(),
                  [](const PendingTile& a, const PendingTile& b) { return a.order < b.order; });

        const int maxUploads = motionActive_ ? 2 : 4;
        const qint64 budgetNs = static_cast<qint64>((motionActive_ ? 2.0 : 3.0) * 1e6);
        QElapsedTimer uploadTimer;
        uploadTimer.start();
        int uploaded = 0;
        for (int i = 0; i < candidates.size(); ++i) {
            if (uploaded > 0
                && (uploaded >= maxUploads || uploadTimer.nsecsElapsed() >= budgetNs)) {
                for (int j = i; j < candidates.size(); ++j) {
                    const PendingTile& rest = candidates.at(j);
                    if (!pendingTileTextures_.contains(rest.key)) {
                        pendingTileTextures_.insert(rest.key, rest);
                    }
                }
                break;
            }
            const PendingTile& tile = candidates.at(i);
            renderer_.updateTileTexture(tile.layerId, tile.coord, tile.image);
            ++uploaded;
        }
        if (!pendingTileTextures_.isEmpty()) {
            // 余量留到后续帧节流上传，避免单帧集中上传造成尖峰。
            requestRender();
        }
    }
    syncCamera();
    if (map_) {
        map_->setViewportSize(width(), height());
    }
    syncRendererSources();
    if (!retiredTile3DSources_.isEmpty()) {
        const auto retired = retiredTile3DSources_;
        retiredTile3DSources_.clear();
        for (auto* src : retired) {
            if (src) src->deleteLater();
        }
    }
    renderer_.render(*map_, camera_);
    if (renderer_.tile3DRenderer().hasPendingUploads()) {
        requestRender();
    }
    if (renderer_.hasDeferredTileUploads()) {
        // 绘制期内存缓存瓦片受上传预算限制：下一帧继续逐张上传。
        requestRender();
    }
    drawVectorFeatures();
    drawScreenLabels();
    drawScaleLineHud();
    drawFpsHud();
    if (renderer_.hasActiveTileFades()) {
        // 淡入期间按刷新节拍续帧；运动期 renderer 已关闭淡入，不会触发。
        requestRender();
    }
    emit renderComplete();
    painting_ = false;
    if (framePending_) {
        scheduleFrame();
    }
}

bool MapWidget::dispatchInteractionsPointerDown(const QPointF& pixel, Qt::MouseButton button,
                                               Qt::KeyboardModifiers modifiers)
{
    if (!map_) {
        return false;
    }
    for (const auto& interaction : map_->interactions()) {
        if (interaction && interaction->active()
            && interaction->handlePointerDown(pixel, button, modifiers)) {
            return true;
        }
    }
    return false;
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
    if (enabled) {
        if (!scaleLineWidget_) {
            addScaleLineControl();
        }
    } else {
        removeScaleLineControl();
    }
    requestRender();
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
    requestRender();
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
    if (scaleLineWidget_ || !map_) {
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
        requestRender();
        return;
    }
    const bool orbitGesture = dragRotateEnabled_
        && ((event->button() == Qt::RightButton)
            || (event->button() == Qt::MiddleButton)
            || (event->button() == Qt::LeftButton
                && (event->modifiers().testFlag(Qt::ShiftModifier)
                    || event->modifiers().testFlag(Qt::AltModifier))));
    if (orbitGesture) {
        rotating_ = true;
        dragging_ = false;
        markMotion();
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
            requestRender();
            return;
        }
    }

    dragging_ = dragPanEnabled_;
    rotating_ = false;
    if (dragging_) {
        markMotion();
    }
    inertiaVelX_ = 0.0;
    inertiaVelY_ = 0.0;
    dragTimer_.restart();
    // 锁定当前相机平面，拖动过程中 screenToGround 使用同一高度。
    dragGroundZ_ = cameraElevation_;
    bool haveClick = false;
    double clickLon = 0.0, clickLat = 0.0;
    if (viewMode() == ViewMode::Mode3D) {
        QVector3D rayOrigin, rayDir;
        if (renderer_.screenToGlobeRay(lastMouse_.x(), lastMouse_.y(), size(), rayOrigin,
                                       rayDir)) {
            haveClick = intersectGlobeEllipsoid(rayOrigin, rayDir, clickLon, clickLat);
        }
    } else {
        const Coordinate g =
            camera_.screenToGround(lastMouse_.x(), lastMouse_.y(), cameraElevation_);
        const Coordinate ll =
            proj::transform(g, map_->view()->projectionCode(), QStringLiteral("EPSG:4326"));
        clickLon = ll.x;
        clickLat = ll.y;
        haveClick = true;
    }
    if (haveClick) {
        emit mapClicked(clickLon, clickLat, sampleElevation(clickLon, clickLat));
    }

    const render::Ray ray = camera_.screenToRay(lastMouse_.x(), lastMouse_.y());
    const QString modelId = renderer_.pickModel(ray);
    if (!modelId.isEmpty()) {
        emit modelClicked(modelId);
    }

    // 3D Tiles picking (local ENU in 2D mode, globe scene in 3D mode).
    render::Tile3DPickResult tile3dHit;
    bool tile3dPicked = false;
    if (viewMode() == ViewMode::Mode3D) {
        QVector3D origin, dir;
        if (renderer_.screenToGlobeRay(lastMouse_.x(), lastMouse_.y(), size(), origin, dir)) {
            tile3dPicked = renderer_.tile3DRenderer().pickGlobe(
                renderer_.globeRenderViewProjection(), origin, dir, lastMouse_, tile3dHit);
        }
    } else {
        tile3dPicked = renderer_.tile3DRenderer().pick2D(*map_, camera_, lastMouse_, tile3dHit);
    }
    if (tile3dPicked && tile3dHit.hit) {
        emit tiles3DClicked(tile3dHit.layerId, tile3dHit.tileId, tile3dHit.lon, tile3dHit.lat,
                            tile3dHit.elev);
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
    if (interactionConsumed || hasActiveDrawPreview() || rotating_ || dragging_) {
        markMotion();
    }
    if (interactionConsumed || hasActiveDrawPreview()) {
        requestRender();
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
            requestRender();
        }
    }
    if (viewMode() == ViewMode::Mode3D) {
        QVector3D rayOrigin, rayDir;
        double lon = 0.0, lat = 0.0;
        if (renderer_.screenToGlobeRay(p.x(), p.y(), size(), rayOrigin, rayDir)
            && intersectGlobeEllipsoid(rayOrigin, rayDir, lon, lat)) {
            emit cursorGeoMoved(lon, lat, sampleElevation(lon, lat));
        }
    } else {
        const Coordinate g = camera_.screenToGround(p.x(), p.y(), cameraElevation_);
        const Coordinate ll =
            proj::transform(g, map_->view()->projectionCode(), QStringLiteral("EPSG:4326"));
        emit cursorGeoMoved(ll.x, ll.y, sampleElevation(ll.x, ll.y));
    }
}

void MapWidget::mouseReleaseEvent(QMouseEvent* event)
{
    dispatchInteractionsPointerUp(mousePos(event), event->button(), event->modifiers());
    if (rotating_) {
        rotating_ = false;
        markMotion();
        return;
    }
    markMotion();
    if (dragging_ && inertiaEnabled_ && dragTimer_.isValid() && dragTimer_.elapsed() < 120) {
        const double speed = std::hypot(inertiaVelX_, inertiaVelY_);
        const double minSpeed = 5.0 * map_->view()->resolution();
        if (speed > minSpeed) {
            inertiaActive_ = true;
            ensureAnimTimerRunning();
        }
    }
    dragging_ = false;
    requestRender();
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
    if (!handled && doubleClickZoomEnabled_ && map_ && event
        && event->button() == Qt::LeftButton && map_->view()) {
        zoomAroundPixel(mousePos(event), map_->view()->zoom() + 1.0);
        event->accept();
        requestRender();
        return;
    }
    if (handled) {
        requestRender();
    }
}

void MapWidget::zoomAroundPixel(const QPointF& pixel, double zoomValue)
{
    if (!map_ || !map_->view()) {
        return;
    }
    markMotion();
    View* view = map_->view();
    const double clamped = std::clamp(zoomValue, view->minZoom(), view->maxZoom());
    const Coordinate before = map_->getCoordinateFromPixel(pixel);
    view->setZoom(clamped);
    if (!before.isFinite()) {
        return;
    }
    const Coordinate after = map_->getCoordinateFromPixel(pixel);
    if (!after.isFinite()) {
        return;
    }
    const Coordinate c = view->center();
    view->setCenter(Coordinate(c.x + (before.x - after.x), c.y + (before.y - after.y)));
}

void MapWidget::keyPressEvent(QKeyEvent* event)
{
    if (map_ && event) {
        for (const auto& interaction : map_->interactions()) {
            if (interaction && interaction->active()
                && interaction->handleKey(event->key(), event->modifiers())) {
                event->accept();
                requestRender();
                return;
            }
        }
        if (keyboardPanZoomEnabled_ && map_->view()) {
            const double stepPx = 80.0;
            QPointF delta;
            double zoomDelta = 0.0;
            switch (event->key()) {
            case Qt::Key_Left: delta = QPointF(-stepPx, 0.0); break;
            case Qt::Key_Right: delta = QPointF(stepPx, 0.0); break;
            case Qt::Key_Up: delta = QPointF(0.0, -stepPx); break;
            case Qt::Key_Down: delta = QPointF(0.0, stepPx); break;
            case Qt::Key_Plus:
            case Qt::Key_Equal: zoomDelta = 0.5; break;
            case Qt::Key_Minus: zoomDelta = -0.5; break;
            default: break;
            }
            if (delta.x() != 0.0 || delta.y() != 0.0) {
                const QPointF centerPx = map_->getPixelFromCoordinate(map_->view()->center());
                const Coordinate target = map_->getCoordinateFromPixel(centerPx + delta);
                if (target.isFinite()) {
                    markMotion();
                    map_->view()->setCenter(target);
                    event->accept();
                    requestRender();
                    return;
                }
            } else if (zoomDelta != 0.0) {
                const QPointF centerPx = map_->getPixelFromCoordinate(map_->view()->center());
                zoomAroundPixel(centerPx, map_->view()->zoom() + zoomDelta);
                event->accept();
                requestRender();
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
    if (angleY == 0 || !wheelZoomEnabled_ || !map_ || !map_->view()) {
        return;
    }
    // Proportional zoom: smooth for high-res trackpads and gentle for discrete wheel notches.
    const double steps = static_cast<double>(angleY) / 120.0;
    const double delta = std::clamp(steps * 0.15, -0.25, 0.25);
    markMotion();
    zoomAroundPixel(maplite::qt::wheelPos(event), map_->view()->zoom() + delta);
    event->accept();
}

bool MapWidget::addControlWidget(QWidget* widget, ControlPosition position, const QString& id)
{
    if (!controlHost_) {
        return false;
    }
    return controlHost_->add(widget, position, id);
}

bool MapWidget::removeControlWidget(QWidget* widget)
{
    if (!controlHost_ || !widget) {
        return false;
    }
    if (widget == scaleLineWidget_) {
        scaleLineWidget_ = nullptr;
        scaleLineEnabled_ = false;
    }
    if (widget == zoomSliderWidget_) {
        zoomSliderWidget_ = nullptr;
    }
    if (!controlHost_->remove(widget)) {
        return false;
    }
    widget->deleteLater();
    return true;
}

QWidget* MapWidget::controlWidget(const QString& id) const
{
    return controlHost_ ? controlHost_->byId(id) : nullptr;
}

QVector<QWidget*> MapWidget::controlWidgets() const
{
    return controlHost_ ? controlHost_->widgets() : QVector<QWidget*>();
}

int MapWidget::controlMargin() const
{
    return controlHost_ ? controlHost_->margin() : 0;
}

void MapWidget::setControlMargin(int px)
{
    if (controlHost_) {
        controlHost_->setMargin(px);
    }
}

ScaleLineWidget* MapWidget::addScaleLineControl(ControlPosition position)
{
    if (scaleLineWidget_) {
        return scaleLineWidget_;
    }
    auto* widget = new ScaleLineWidget(this);
    if (map_ && map_->view()) {
        widget->setView(map_->view());
        connect(map_->view(), &View::viewChanged, widget, &ScaleLineWidget::refresh);
    }
    if (!addControlWidget(widget, position, QStringLiteral("scale-line-widget"))) {
        delete widget;
        return nullptr;
    }
    scaleLineWidget_ = widget;
    scaleLineEnabled_ = true;
    return widget;
}

void MapWidget::removeScaleLineControl()
{
    scaleLineEnabled_ = false;
    if (scaleLineWidget_) {
        QWidget* widget = scaleLineWidget_;
        scaleLineWidget_ = nullptr;
        removeControlWidget(widget);
    }
}

ZoomSliderWidget* MapWidget::addZoomSliderControl(ControlPosition position,
                                                  Qt::Orientation orientation,
                                                  bool showButtons)
{
    if (zoomSliderWidget_) {
        return zoomSliderWidget_;
    }
    auto* widget = new ZoomSliderWidget(orientation, showButtons, this);
    View* view = map_ ? map_->view() : nullptr;
    if (view) {
        widget->setZoomRange(view->minZoom(), view->maxZoom());
        widget->setZoom(view->zoom());
        connect(widget, &ZoomSliderWidget::zoomRequested, this, [this](double z) {
            if (map_ && map_->view()) {
                map_->view()->setZoom(z);
            }
        });
        connect(view, &View::zoomChanged, widget, [widget](double z) {
            widget->setZoom(z);
        });
        connect(view, &View::viewChanged, widget, [widget, this]() {
            if (map_ && map_->view()) {
                widget->setZoomRange(map_->view()->minZoom(), map_->view()->maxZoom());
                widget->setZoom(map_->view()->zoom());
            }
        });
    }
    if (!addControlWidget(widget, position, QStringLiteral("zoom-slider"))) {
        delete widget;
        return nullptr;
    }
    zoomSliderWidget_ = widget;
    return widget;
}

void MapWidget::removeZoomSliderControl()
{
    if (zoomSliderWidget_) {
        QWidget* widget = zoomSliderWidget_;
        zoomSliderWidget_ = nullptr;
        removeControlWidget(widget);
    }
}

void MapWidget::resizeEvent(QResizeEvent* event)
{
    QOpenGLWidget::resizeEvent(event);
    if (controlHost_) {
        controlHost_->layout();
    }
    updateOverlayWidgets();
}

// ---------------------------------------------------------------------------
// Export (REQ-EXP-01)
// ---------------------------------------------------------------------------

double MapWidget::groundResolutionForScale(double scaleDenominator, double dpi)
{
    if (!(scaleDenominator > 0.0) || !(dpi > 0.0)) {
        return 0.0;
    }
    return scaleDenominator * 0.0254 / dpi;
}

QImage MapWidget::renderToImage(const QSize& logicalSize, double pixelRatio,
                                bool includeControls)
{
    if (!map_ || !map_->view()) {
        return QImage();
    }
    const QSize logical = (logicalSize.isValid() && !logicalSize.isEmpty())
        ? logicalSize : size();
    if (logical.width() <= 0 || logical.height() <= 0) {
        return QImage();
    }
    const double ratio = std::clamp(pixelRatio > 0.0 ? pixelRatio : 1.0, 0.25, 8.0);
    const QSize physical(std::max(1, static_cast<int>(std::lround(logical.width() * ratio))),
                         std::max(1, static_cast<int>(std::lround(logical.height() * ratio))));

    QImage result;
    bool renderedGl = false;
    render::MapCamera cam;
    cam.setViewportSize(logical);
    cam.updateFromView(*map_->view(), cameraElevation_);

    if (glReady_ && gl_ && context() && context()->isValid()) {
        makeCurrent();
        QOpenGLFramebufferObjectFormat fmt;
        fmt.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        QOpenGLFramebufferObject fbo(physical, fmt);
        if (fbo.isValid()) {
            GLint prevFbo = 0;
            gl_->glGetIntegerv(0x8CA6 /*GL_FRAMEBUFFER_BINDING*/, &prevFbo);
            if (fbo.bind()) {
                gl_->glViewport(0, 0, physical.width(), physical.height());
                const double savedPr = renderer_.pixelRatio();
                const double savedLs = renderer_.labelScale();
                const bool savedLabels = renderer_.screenLabelsEnabled();
                renderer_.setPixelRatio(ratio);
                renderer_.setLabelScale(userDisplayScale());
                renderer_.setScreenLabelsEnabled(screenSpaceLabelsEnabled());
                syncRendererSources();
                // 导出是离屏一次性任务：关闭运动降级并放开上传预算，保证单帧补齐纹理。
                const bool savedMotion = renderer_.motionActive();
                if (savedMotion) {
                    renderer_.setMotionActive(false);
                }
                renderer_.setInlineUploadUnlimited(true);
                renderer_.render(*map_, cam);
                renderer_.setInlineUploadUnlimited(false);
                if (savedMotion) {
                    renderer_.setMotionActive(true);
                }
                result = fbo.toImage();
                renderer_.setPixelRatio(savedPr);
                renderer_.setLabelScale(savedLs);
                renderer_.setScreenLabelsEnabled(savedLabels);
                fbo.release();
                renderedGl = !result.isNull();
            }
            gl_->glBindFramebuffer(0x8D40 /*GL_FRAMEBUFFER*/, static_cast<GLuint>(prevFbo));
        }
        // Restore widget paint viewport.
        const qreal dpr = devicePixelRatioF();
        gl_->glViewport(0, 0, static_cast<GLsizei>(width() * dpr),
                        static_cast<GLsizei>(height() * dpr));
        doneCurrent();
    }

    if (!renderedGl) {
        // CPU fallback: works offscreen / without GL context.
        result = QImage(physical, QImage::Format_ARGB32_Premultiplied);
        result.fill(QColor(20, 34, 56));
        QPainter painter(&result);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.scale(ratio, ratio);

        const View* view = map_->view();
        const QString viewProj = view->projectionCode();
        const Coordinate origin = cam.origin();
        const QMatrix4x4 vp = cam.viewProjection();
        auto projectLocal = [&](const Coordinate& inViewProj, QPointF* out) -> bool {
            const QVector4D clip = vp * QVector4D(static_cast<float>(inViewProj.x - origin.x),
                                                  static_cast<float>(inViewProj.y - origin.y),
                                                  0.f, 1.f);
            if (std::abs(clip.w()) < 1e-9f) {
                return false;
            }
            const float nx = clip.x() / clip.w();
            const float ny = clip.y() / clip.w();
            *out = QPointF((nx * 0.5f + 0.5f) * logical.width(),
                           (1.0f - (ny * 0.5f + 0.5f)) * logical.height());
            return true;
        };

        // 1) Tile layers (in z-order) drawn from memory/disk/synchronous sources.
        const auto configs = tileLayerConfigs();
        const Extent viewExt = view->calculateExtent(logical.width(), logical.height());
        for (const auto& cfg : configs) {
            if (!cfg.source || cfg.opacity <= 0.0 || cfg.minZoom > cfg.maxZoom) {
                continue;
            }
            if (view->zoom() < cfg.minZoom || view->zoom() > cfg.maxZoom) {
                continue;
            }
            const QString srcProj = cfg.source->projectionCode().isEmpty()
                ? QStringLiteral("EPSG:3857") : cfg.source->projectionCode();
            const TileGrid grid = cfg.tileGrid.resolutions().isEmpty()
                ? TileGrid::createForProjection(srcProj) : cfg.tileGrid;
            const int z = std::clamp(grid.zoomForResolution(view->resolution()),
                                     grid.minZoom(), std::min(grid.maxZoom(), 20));
            Extent srcExt = viewExt;
            if (srcProj.compare(viewProj, Qt::CaseInsensitive) != 0) {
                srcExt = proj::transformExtent(viewExt, viewProj, srcProj);
            }
            if (!srcExt.isValid()) {
                continue;
            }
            const double cxw = srcExt.center().x;
            const double cyw = srcExt.center().y;
            const double halfSpan = 1.2 * std::max(srcExt.width(), srcExt.height()) * 0.5;
            srcExt = Extent(cxw - halfSpan, cyw - halfSpan, cxw + halfSpan, cyw + halfSpan);
            int minX = 0, maxX = -1, minY = 0, maxY = -1;
            grid.tileRangeForExtent(srcExt, z, minX, maxX, minY, maxY);
            int maxXIdx = (z >= 0 && z < 24) ? ((1 << z) - 1) : 0x7fffffff;
            int maxYIdx = maxXIdx;
            const double gres = grid.resolution(z);
            if (grid.tileSize() > 0 && gres > 0.0 && grid.extent().isValid()) {
                maxXIdx = std::max(0, static_cast<int>(std::llround(
                    grid.extent().width() / (static_cast<double>(grid.tileSize()) * gres))) - 1);
                maxYIdx = std::max(0, static_cast<int>(std::llround(
                    grid.extent().height() / (static_cast<double>(grid.tileSize()) * gres))) - 1);
            }
            minX = std::clamp(minX, 0, maxXIdx);
            maxX = std::clamp(maxX, 0, maxXIdx);
            minY = std::clamp(minY, 0, maxYIdx);
            maxY = std::clamp(maxY, 0, maxYIdx);
            painter.save();
            if (!cfg.viewportClip.isEmpty()) {
                painter.setClipRect(QRectF(cfg.viewportClip.x() * logical.width(),
                                           cfg.viewportClip.y() * logical.height(),
                                           cfg.viewportClip.width() * logical.width(),
                                           cfg.viewportClip.height() * logical.height()),
                                    Qt::IntersectClip);
            }
            for (int ty = minY; ty <= maxY; ++ty) {
                for (int tx = minX; tx <= maxX; ++tx) {
                    const TileCoord tc{z, tx, ty};
                    const Extent te = grid.tileExtent(tc);
                    if (cfg.extentLimit.isValid() && !cfg.extentLimit.intersects(te)) {
                        continue;
                    }
                    const QImage img = cfg.source->getTile(tc);
                    if (img.isNull()) {
                        continue;
                    }
                    Coordinate corners[4] = {
                        Coordinate(te.minX, te.maxY), Coordinate(te.maxX, te.maxY),
                        Coordinate(te.maxX, te.minY), Coordinate(te.minX, te.minY)
                    };
                    QPolygonF dst;
                    bool ok = true;
                    for (Coordinate& corner : corners) {
                        if (srcProj.compare(viewProj, Qt::CaseInsensitive) != 0) {
                            corner = proj::transform(corner, srcProj, viewProj);
                            if (!corner.isFinite()) {
                                ok = false;
                                break;
                            }
                        }
                        QPointF pt;
                        if (!projectLocal(corner, &pt)) {
                            ok = false;
                            break;
                        }
                        dst << pt;
                    }
                    if (!ok) {
                        continue;
                    }
                    QPolygonF srcQuad;
                    srcQuad << QPointF(0, 0) << QPointF(img.width(), 0)
                            << QPointF(img.width(), img.height())
                            << QPointF(0, img.height());
                    QTransform quad;
                    if (!QTransform::quadToQuad(srcQuad, dst, quad)) {
                        continue;
                    }
                    painter.save();
                    painter.setOpacity(std::clamp(cfg.opacity, 0.0, 1.0));
                    painter.setTransform(quad, true);
                    painter.drawImage(0, 0, img);
                    painter.restore();
                }
            }
            painter.restore();
        }

        // 2) Vector & vector-tile layers via the same renderer used on screen.
        render::VectorStyleRenderer::paint(painter, *map_, cam);
        render::HeatmapRenderer::paintLayers(painter, *map_, cam, logical);
        render::WindFieldRenderer::paintLayers(painter, *map_, cam, logical);
        render::GpuPointRenderer::paintCpu(painter, *map_, cam);
        for (auto it = customLayerRenderers_.cbegin(); it != customLayerRenderers_.cend(); ++it) {
            if (it.value()) {
                it.value()(painter, logical, cam);
            }
        }
        painter.end();
    } else {
        // Overlay vectors onto the GL framebuffer image.
        QPainter painter(&result);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        painter.scale(ratio, ratio);
        render::VectorStyleRenderer::paint(painter, *map_, cam);
        render::HeatmapRenderer::paintLayers(painter, *map_, cam, logical);
        render::WindFieldRenderer::paintLayers(painter, *map_, cam, logical);
        painter.end();
    }

    if (includeControls && logical == size()) {
        QPainter p(&result);
        p.scale(ratio, ratio);
        const auto controls = controlWidgets();
        for (QWidget* w : controls) {
            if (!w || !w->isVisible()) {
                continue;
            }
            const QPoint pos = w->mapTo(this, QPoint(0, 0));
            w->render(&p, pos, QRegion(), QWidget::DrawChildren);
        }
        p.end();
    }
    return result;
}

bool MapWidget::exportImage(const QString& path, const QSize& logicalSize,
                            double pixelRatio, bool includeControls)
{
    if (path.isEmpty()) {
        return false;
    }
    const QImage img = renderToImage(logicalSize, pixelRatio, includeControls);
    if (img.isNull()) {
        return false;
    }
    return img.save(path);
}

bool MapWidget::exportPdf(const QString& path, const QSizeF& pageSizeMm)
{
    if (path.isEmpty() || !(pageSizeMm.width() > 0.0) || !(pageSizeMm.height() > 0.0)) {
        return false;
    }
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(pageSizeMm, QPageSize::Millimeter));
    writer.setResolution(150);
    const QSize pagePx(writer.width(), writer.height());
    const QImage img = renderToImage(pagePx, 1.0, false);
    if (img.isNull()) {
        return false;
    }
    QPainter painter(&writer);
    painter.drawImage(0, 0, img);
    painter.end();
    return QFileInfo(path).exists() && QFileInfo(path).size() > 0;
}

bool MapWidget::exportImageAtScale(const QString& path, double scaleDenominator, double dpi,
                                   const Extent& extent, bool includeControls)
{
    if (path.isEmpty() || !(scaleDenominator > 0.0) || !(dpi > 0.0) || !map_ || !map_->view()) {
        return false;
    }
    const double res = groundResolutionForScale(scaleDenominator, dpi);
    if (!(res > 0.0)) {
        return false;
    }
    QSize logical = size();
    if (extent.isValid() && !extent.isEmpty()) {
        logical = QSize(std::max(1, static_cast<int>(std::ceil(extent.width() / res))),
                        std::max(1, static_cast<int>(std::ceil(extent.height() / res))));
    }
    if (logical.width() <= 0 || logical.height() <= 0 || logical.width() > 16384
        || logical.height() > 16384) {
        return false;
    }

    View* view = map_->view();
    const QSignalBlocker blocker(view);
    const Coordinate savedCenter = view->center();
    const double savedZoom = view->zoom();
    const double savedRotation = view->rotation();
    const double savedPitch = view->pitch();
    const double savedMinZoom = view->minZoom();
    const double savedMaxZoom = view->maxZoom();
    const double savedPadT = view->paddingTop();
    const double savedPadR = view->paddingRight();
    const double savedPadB = view->paddingBottom();
    const double savedPadL = view->paddingLeft();

    view->setMinZoom(View::kMinZoom);
    view->setMaxZoom(View::kMaxZoom);
    view->clearPadding();
    if (extent.isValid() && !extent.isEmpty()) {
        view->setCenter(extent.center());
    }
    view->setResolution(res);
    const QImage img = renderToImage(logical, 1.0, includeControls);

    // Restore view state (signals blocked; force repaint once).
    view->setMinZoom(savedMinZoom);
    view->setMaxZoom(savedMaxZoom);
    view->setCenter(savedCenter);
    view->setZoom(savedZoom);
    view->setRotation(savedRotation);
    view->setPitch(savedPitch);
    view->setPadding(savedPadT, savedPadR, savedPadB, savedPadL);

    if (img.isNull()) {
        return false;
    }
    requestRender();
    return img.save(path);
}

// ---------------------------------------------------------------------------
// State persistence, URL links & bookmarks (REQ-EXP-02)
// ---------------------------------------------------------------------------

namespace {

QJsonObject baseLayerState(const layer::BaseLayer& l)
{
    QJsonObject o;
    o.insert(QStringLiteral("id"), l.id());
    o.insert(QStringLiteral("name"), l.name());
    o.insert(QStringLiteral("type"), layerTypeToString(l.layerType()));
    o.insert(QStringLiteral("visible"), l.visible());
    o.insert(QStringLiteral("opacity"), l.opacity());
    o.insert(QStringLiteral("zIndex"), l.zIndex());
    o.insert(QStringLiteral("minZoom"), l.minZoom());
    o.insert(QStringLiteral("maxZoom"), l.maxZoom());
    return o;
}

void collectLayerStates(const std::shared_ptr<layer::BaseLayer>& l, QJsonArray& out)
{
    if (!l) {
        return;
    }
    out.append(baseLayerState(*l));
    if (auto group = std::dynamic_pointer_cast<layer::LayerGroup>(l)) {
        for (const auto& child : group->layers()) {
            collectLayerStates(child, out);
        }
    }
}

bool readFiniteNumber(const QJsonValue& v, double& out)
{
    if (!v.isDouble()) {
        return false;
    }
    const double d = v.toDouble();
    if (!std::isfinite(d)) {
        return false;
    }
    out = d;
    return true;
}

} // namespace

QJsonObject MapWidget::saveState() const
{
    QJsonObject o;
    o.insert(QStringLiteral("version"), 1);
    if (!map_ || !map_->view()) {
        return o;
    }
    const View* v = map_->view();
    const Coordinate ll = proj::transform(v->center(), v->projectionCode(),
                                          QStringLiteral("EPSG:4326"));
    o.insert(QStringLiteral("center"), QJsonArray{ll.x, ll.y});
    o.insert(QStringLiteral("zoom"), v->zoom());
    o.insert(QStringLiteral("rotationDeg"), v->rotation() * 180.0 / proj::kPi);
    o.insert(QStringLiteral("pitchDeg"), v->pitch());
    o.insert(QStringLiteral("mode"), viewMode() == ViewMode::Mode3D ? QStringLiteral("3D")
                                                                   : QStringLiteral("2D"));
    o.insert(QStringLiteral("projection"), v->projectionCode());
    o.insert(QStringLiteral("padding"),
             QJsonArray{v->paddingTop(), v->paddingRight(), v->paddingBottom(), v->paddingLeft()});
    QJsonArray layers;
    for (const auto& layer : map_->layersByZIndex()) {
        collectLayerStates(layer, layers);
    }
    o.insert(QStringLiteral("layers"), layers);
    return o;
}

bool MapWidget::restoreState(const QJsonObject& state, QString* error)
{
    auto fail = [&](const QString& msg) {
        if (error) {
            *error = msg;
        }
        return false;
    };
    if (!map_ || !map_->view()) {
        return fail(QStringLiteral("map not initialized"));
    }
    if (state.value(QStringLiteral("version")).toInt() != 1) {
        return fail(QStringLiteral("unsupported state version"));
    }
    const View* view = map_->view();
    const QJsonArray center = state.value(QStringLiteral("center")).toArray();
    double lon = 0.0, lat = 0.0, zoom = 0.0, rotationDeg = 0.0, pitch = 0.0;
    if (center.size() != 2 || !readFiniteNumber(center.at(0), lon)
        || !readFiniteNumber(center.at(1), lat)) {
        return fail(QStringLiteral("invalid center"));
    }
    if (lon < -180.0 || lon > 180.0 || lat < -90.0 || lat > 90.0) {
        return fail(QStringLiteral("center out of range"));
    }
    if (!readFiniteNumber(state.value(QStringLiteral("zoom")), zoom) || zoom < View::kMinZoom
        || zoom > View::kMaxZoom) {
        return fail(QStringLiteral("invalid zoom"));
    }
    const QJsonValue rotVal = state.value(QStringLiteral("rotationDeg"));
    if (!rotVal.isUndefined() && (!readFiniteNumber(rotVal, rotationDeg)
                                  || std::abs(rotationDeg) > 3600.0)) {
        return fail(QStringLiteral("invalid rotation"));
    }
    const QJsonValue pitchVal = state.value(QStringLiteral("pitchDeg"));
    if (!pitchVal.isUndefined()
        && (!readFiniteNumber(pitchVal, pitch) || pitch < 0.0 || pitch > View::kMaxPitch3D)) {
        return fail(QStringLiteral("invalid pitch"));
    }
    const QString modeStr = state.value(QStringLiteral("mode")).toString(QStringLiteral("2D"));
    if (modeStr != QStringLiteral("2D") && modeStr != QStringLiteral("3D")) {
        return fail(QStringLiteral("invalid mode"));
    }
    const QString projCode = state.value(QStringLiteral("projection"))
                                 .toString(QStringLiteral("EPSG:3857")).trimmed().toUpper();
    if (!proj::ProjectionRegistry::instance().has(projCode)) {
        return fail(QStringLiteral("unknown projection"));
    }
    double pad[4] = {0.0, 0.0, 0.0, 0.0};
    const QJsonValue padVal = state.value(QStringLiteral("padding"));
    if (!padVal.isUndefined()) {
        const QJsonArray pa = padVal.toArray();
        if (pa.size() != 4) {
            return fail(QStringLiteral("invalid padding"));
        }
        for (int i = 0; i < 4; ++i) {
            if (!readFiniteNumber(pa.at(i), pad[i]) || pad[i] < 0.0 || pad[i] > 10000.0) {
                return fail(QStringLiteral("invalid padding"));
            }
        }
    }

    struct LayerUpdate {
        QString id;
        bool hasVisible = false; bool visible = true;
        bool hasOpacity = false; double opacity = 1.0;
        bool hasZIndex = false; int zIndex = 0;
        bool hasMinZoom = false; double minZoom = 0.0;
        bool hasMaxZoom = false; double maxZoom = 22.0;
    };
    QVector<LayerUpdate> updates;
    const QJsonValue layersVal = state.value(QStringLiteral("layers"));
    if (!layersVal.isUndefined()) {
        if (!layersVal.isArray()) {
            return fail(QStringLiteral("invalid layers"));
        }
        const QJsonArray arr = layersVal.toArray();
        for (const QJsonValue& lv : arr) {
            if (!lv.isObject()) {
                return fail(QStringLiteral("invalid layer entry"));
            }
            const QJsonObject lo = lv.toObject();
            LayerUpdate u;
            u.id = lo.value(QStringLiteral("id")).toString();
            if (u.id.isEmpty()) {
                return fail(QStringLiteral("layer missing id"));
            }
            if (lo.contains(QStringLiteral("visible"))) {
                if (!lo.value(QStringLiteral("visible")).isBool()) {
                    return fail(QStringLiteral("invalid layer visible"));
                }
                u.hasVisible = true;
                u.visible = lo.value(QStringLiteral("visible")).toBool();
            }
            if (lo.contains(QStringLiteral("opacity"))) {
                if (!readFiniteNumber(lo.value(QStringLiteral("opacity")), u.opacity)
                    || u.opacity < 0.0 || u.opacity > 1.0) {
                    return fail(QStringLiteral("invalid layer opacity"));
                }
                u.hasOpacity = true;
            }
            if (lo.contains(QStringLiteral("zIndex"))) {
                const QJsonValue zv = lo.value(QStringLiteral("zIndex"));
                if (!zv.isDouble()) {
                    return fail(QStringLiteral("invalid layer zIndex"));
                }
                u.hasZIndex = true;
                u.zIndex = zv.toInt();
            }
            if (lo.contains(QStringLiteral("minZoom"))) {
                if (!readFiniteNumber(lo.value(QStringLiteral("minZoom")), u.minZoom)
                    || u.minZoom < 0.0 || u.minZoom > 22.0) {
                    return fail(QStringLiteral("invalid layer minZoom"));
                }
                u.hasMinZoom = true;
            }
            if (lo.contains(QStringLiteral("maxZoom"))) {
                if (!readFiniteNumber(lo.value(QStringLiteral("maxZoom")), u.maxZoom)
                    || u.maxZoom < 0.0 || u.maxZoom > 22.0) {
                    return fail(QStringLiteral("invalid layer maxZoom"));
                }
                u.hasMaxZoom = true;
            }
            updates.append(u);
        }
    }

    const Coordinate centerProj = proj::transform(Coordinate(lon, lat), QStringLiteral("EPSG:4326"),
                                                  projCode);
    if (!centerProj.isFinite()) {
        return fail(QStringLiteral("center cannot be transformed to projection"));
    }
    Q_UNUSED(view);

    View* viewMut = map_->view();
    {
        const QSignalBlocker blocker(viewMut);
        viewMut->setMode(modeStr == QStringLiteral("3D") ? ViewMode::Mode3D : ViewMode::Mode2D);
        viewMut->setProjection(projCode);
        viewMut->setCenter(centerProj);
        viewMut->setZoom(zoom);
        viewMut->setRotation(rotationDeg * proj::kPi / 180.0);
        viewMut->setPitch(pitch);
        viewMut->setPadding(pad[0], pad[1], pad[2], pad[3]);
        for (const LayerUpdate& u : updates) {
            auto l = map_->layerById(u.id);
            if (!l) {
                continue;
            }
            if (u.hasVisible) l->setVisible(u.visible);
            if (u.hasOpacity) l->setOpacity(u.opacity);
            if (u.hasMinZoom) l->setMinZoom(u.minZoom);
            if (u.hasMaxZoom) l->setMaxZoom(u.maxZoom);
            if (u.hasZIndex) l->setZIndex(u.zIndex);
        }
    }
    emit viewChanged();
    if (error) {
        error->clear();
    }
    requestRender();
    return true;
}

QString MapWidget::stateToUrlQuery() const
{
    if (!map_ || !map_->view()) {
        return QString();
    }
    const View* v = map_->view();
    const Coordinate ll = proj::transform(v->center(), v->projectionCode(),
                                          QStringLiteral("EPSG:4326"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("lon"), QString::number(ll.x, 'f', 7));
    q.addQueryItem(QStringLiteral("lat"), QString::number(ll.y, 'f', 7));
    q.addQueryItem(QStringLiteral("zoom"), QString::number(v->zoom(), 'f', 4));
    q.addQueryItem(QStringLiteral("rot"),
                   QString::number(v->rotation() * 180.0 / proj::kPi, 'f', 3));
    q.addQueryItem(QStringLiteral("pitch"), QString::number(v->pitch(), 'f', 3));
    q.addQueryItem(QStringLiteral("mode"),
                   viewMode() == ViewMode::Mode3D ? QStringLiteral("3D") : QStringLiteral("2D"));
    q.addQueryItem(QStringLiteral("proj"), v->projectionCode());
    if (v->hasPadding()) {
        q.addQueryItem(QStringLiteral("pad"),
                       QStringLiteral("%1,%2,%3,%4")
                           .arg(v->paddingTop()).arg(v->paddingRight())
                           .arg(v->paddingBottom()).arg(v->paddingLeft()));
    }
    return q.toString(QUrl::FullyEncoded);
}

bool MapWidget::restoreFromUrlQuery(const QString& query, QString* error)
{
    auto fail = [&](const QString& msg) {
        if (error) {
            *error = msg;
        }
        return false;
    };
    if (query.size() > 4096) {
        return fail(QStringLiteral("query too long"));
    }
    QString qs = query;
    if (qs.startsWith(QLatin1Char('?'))) {
        qs.remove(0, 1);
    }
    const QUrlQuery q(qs);
    auto parseNumber = [&](const QString& key, double& out, bool required) -> bool {
        if (!q.hasQueryItem(key)) {
            return !required;
        }
        bool ok = false;
        out = q.queryItemValue(key, QUrl::FullyDecoded).toDouble(&ok);
        return ok && std::isfinite(out);
    };
    double lon = 0.0, lat = 0.0, zoom = 0.0, rot = 0.0, pitch = 0.0;
    if (!parseNumber(QStringLiteral("lon"), lon, true)
        || !parseNumber(QStringLiteral("lat"), lat, true)
        || !parseNumber(QStringLiteral("zoom"), zoom, true)) {
        return fail(QStringLiteral("invalid required coordinate/zoom parameter"));
    }
    if (!parseNumber(QStringLiteral("rot"), rot, false)
        || !parseNumber(QStringLiteral("pitch"), pitch, false)) {
        return fail(QStringLiteral("invalid numeric parameter"));
    }
    QJsonObject state;
    state.insert(QStringLiteral("version"), 1);
    state.insert(QStringLiteral("center"), QJsonArray{lon, lat});
    state.insert(QStringLiteral("zoom"), zoom);
    state.insert(QStringLiteral("rotationDeg"), rot);
    state.insert(QStringLiteral("pitchDeg"), pitch);
    state.insert(QStringLiteral("mode"),
                 q.queryItemValue(QStringLiteral("mode")).isEmpty()
                     ? QStringLiteral("2D") : q.queryItemValue(QStringLiteral("mode")));
    state.insert(QStringLiteral("projection"),
                 q.queryItemValue(QStringLiteral("proj")).isEmpty()
                     ? QStringLiteral("EPSG:3857") : q.queryItemValue(QStringLiteral("proj")));
    if (q.hasQueryItem(QStringLiteral("pad"))) {
        const QStringList parts = q.queryItemValue(QStringLiteral("pad")).split(QLatin1Char(','));
        if (parts.size() != 4) {
            return fail(QStringLiteral("invalid padding"));
        }
        QJsonArray pa;
        for (const QString& part : parts) {
            bool ok = false;
            const double d = part.toDouble(&ok);
            if (!ok || !std::isfinite(d)) {
                return fail(QStringLiteral("invalid padding"));
            }
            pa.append(d);
        }
        state.insert(QStringLiteral("padding"), pa);
    }
    return restoreState(state, error);
}

bool MapWidget::addBookmark(const QString& name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.size() > 128) {
        return false;
    }
    bookmarks_.insert(trimmed, saveState());
    return true;
}

bool MapWidget::removeBookmark(const QString& name)
{
    return bookmarks_.remove(name.trimmed()) > 0;
}

QStringList MapWidget::bookmarks() const
{
    QStringList keys = bookmarks_.keys();
    keys.sort();
    return keys;
}

bool MapWidget::gotoBookmark(const QString& name)
{
    const auto it = bookmarks_.constFind(name.trimmed());
    if (it == bookmarks_.constEnd()) {
        return false;
    }
    return restoreState(it.value());
}

bool MapWidget::saveBookmarks(const QString& path) const
{
    if (path.isEmpty()) {
        return false;
    }
    QJsonObject root;
    for (auto it = bookmarks_.constBegin(); it != bookmarks_.constEnd(); ++it) {
        root.insert(it.key(), it.value());
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return f.commit();
}

bool MapWidget::loadBookmarks(const QString& path, QString* error)
{
    auto fail = [&](const QString& msg) {
        if (error) {
            *error = msg;
        }
        return false;
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return fail(QStringLiteral("cannot open bookmarks file"));
    }
    const QByteArray data = f.readAll();
    if (data.size() > 4 * 1024 * 1024) {
        return fail(QStringLiteral("bookmarks file too large"));
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        return fail(QStringLiteral("invalid bookmarks JSON"));
    }
    const QJsonObject root = doc.object();
    QHash<QString, QJsonObject> loaded;
    for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
        if (it.key().trimmed().isEmpty() || !it.value().isObject()) {
            return fail(QStringLiteral("invalid bookmark entry"));
        }
        loaded.insert(it.key(), it.value().toObject());
    }
    bookmarks_ = loaded;
    if (error) {
        error->clear();
    }
    return true;
}

// ---------------------------------------------------------------------------
// Overlay widget host (REQ-UI-03)
// ---------------------------------------------------------------------------

bool MapWidget::addOverlayWidget(const QString& id, QWidget* widget, const Coordinate& position,
                                 OverlayPositioning positioning, const QPointF& offset)
{
    if (!map_ || id.isEmpty() || !widget) {
        return false;
    }
    if (overlayWidgets_.contains(id) || map_->overlayById(id)) {
        return false;
    }
    auto overlay = std::make_shared<Overlay>(this);
    overlay->setId(id);
    overlay->setPosition(position);
    overlay->setOffset(offset);
    overlay->setPositioning(positioning);
    map_->addOverlay(overlay);
    connect(overlay.get(), &Overlay::changed, this, &MapWidget::updateOverlayWidgets);
    connect(overlay.get(), &Overlay::positionChanged, this, &MapWidget::updateOverlayWidgets);
    widget->setParent(this);
    if (widget->accessibleName().isEmpty()) {
        if (!widget->toolTip().isEmpty()) {
            widget->setAccessibleName(widget->toolTip());
        } else {
            widget->setAccessibleName(id);
        }
    }
    widget->show();
    widget->raise();
    overlayWidgets_.insert(id, widget);
    updateOverlayWidgets();
    return true;
}

bool MapWidget::setOverlayPosition(const QString& id, const Coordinate& position)
{
    if (!map_) {
        return false;
    }
    auto ov = map_->overlayById(id);
    if (!ov) {
        return false;
    }
    ov->setPosition(position);
    updateOverlayWidgets();
    return true;
}

bool MapWidget::setOverlayOffset(const QString& id, const QPointF& offset)
{
    if (!map_) {
        return false;
    }
    auto ov = map_->overlayById(id);
    if (!ov) {
        return false;
    }
    ov->setOffset(offset);
    updateOverlayWidgets();
    return true;
}

bool MapWidget::setOverlayPositioning(const QString& id, OverlayPositioning positioning)
{
    if (!map_) {
        return false;
    }
    auto ov = map_->overlayById(id);
    if (!ov) {
        return false;
    }
    ov->setPositioning(positioning);
    updateOverlayWidgets();
    return true;
}

bool MapWidget::removeOverlayWidget(const QString& id)
{
    if (!overlayWidgets_.contains(id)) {
        return false;
    }
    QWidget* widget = overlayWidgets_.take(id);
    if (map_) {
        map_->removeOverlay(id);
    }
    if (widget) {
        widget->hide();
        widget->setParent(nullptr);
        widget->deleteLater();
    }
    return true;
}

void MapWidget::hideOverlay(const QString& id)
{
    if (map_) {
        if (auto ov = map_->overlayById(id)) {
            ov->setVisible(false);
        }
    }
    if (QWidget* w = overlayWidgets_.value(id, nullptr)) {
        w->hide();
    }
}

QWidget* MapWidget::overlayWidget(const QString& id) const
{
    return overlayWidgets_.value(id, nullptr);
}

QStringList MapWidget::overlayWidgetIds() const
{
    QStringList ids = overlayWidgets_.keys();
    ids.sort();
    return ids;
}

QWidget* MapWidget::showOverlayPopup(const QString& id, QWidget* content, const Coordinate& position,
                                     OverlayPositioning positioning, const QPointF& offset)
{
    if (!content) {
        return nullptr;
    }
    removeOverlayWidget(id);
    if (!addOverlayWidget(id, content, position, positioning, offset)) {
        return nullptr;
    }
    return content;
}

QWidget* MapWidget::showOverlayTooltip(const QString& id, const QString& text,
                                       const Coordinate& position, int timeoutMs)
{
    auto* label = new QLabel(text, this);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setMaximumWidth(320);
    label->setStyleSheet(QStringLiteral(
        "QLabel { background-color: rgba(255,255,255,240); color: #222;"
        " border: 1px solid #9aa4b2; border-radius: 4px; padding: 6px 8px; }"));
    label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    label->setToolTip(text);
    if (!showOverlayPopup(id, label, position, OverlayPositioning::BottomCenter,
                          QPointF(0.0, -10.0))) {
        delete label;
        return nullptr;
    }
    if (timeoutMs > 0) {
        QPointer<MapWidget> self(this);
        QTimer::singleShot(timeoutMs, this, [self, id]() {
            if (self) {
                self->removeOverlayWidget(id);
            }
        });
    }
    return label;
}

void MapWidget::updateOverlayWidgets()
{
    if (!map_ || !map_->view() || overlayWidgets_.isEmpty()) {
        return;
    }
    render::MapCamera cam;
    cam.setViewportSize(size());
    cam.updateFromView(*map_->view(), cameraElevation_);
    const QMatrix4x4 vp = cam.viewProjection();
    const Coordinate origin = cam.origin();
    const double w = static_cast<double>(std::max(1, width()));
    const double h = static_cast<double>(std::max(1, height()));
    for (const auto& overlay : map_->overlays()) {
        if (!overlay) {
            continue;
        }
        QWidget* widget = overlayWidgets_.value(overlay->id(), nullptr);
        if (!widget) {
            continue;
        }
        if (!overlay->visible()) {
            widget->hide();
            continue;
        }
        const Coordinate pos = overlay->position();
        if (!pos.isFinite()) {
            widget->hide();
            continue;
        }
        const QVector4D clip = vp * QVector4D(static_cast<float>(pos.x - origin.x),
                                              static_cast<float>(pos.y - origin.y), 0.f, 1.f);
        if (std::abs(clip.w()) < 1e-9f) {
            widget->hide();
            continue;
        }
        const float nx = clip.x() / clip.w();
        const float ny = clip.y() / clip.w();
        if (nx < -1.5f || nx > 1.5f || ny < -1.5f || ny > 1.5f) {
            widget->hide();
            continue;
        }
        const QPointF anchor((nx * 0.5 + 0.5) * w, (1.0 - (ny * 0.5 + 0.5)) * h);
        QSizeF sz(widget->size());
        if (sz.isEmpty()) {
            widget->adjustSize();
            sz = QSizeF(widget->size());
        }
        const QPointF topLeft = overlay->computeScreenPosition(anchor, sz);
        widget->move(QPoint(static_cast<int>(std::lround(topLeft.x())),
                            static_cast<int>(std::lround(topLeft.y()))));
        widget->show();
        widget->raise();
    }
}

// ---------------------------------------------------------------------------
// Built-in controls (REQ-UI-02)
// ---------------------------------------------------------------------------

RotateControlWidget* MapWidget::addRotateControl(ControlPosition position)
{
    auto* w = new RotateControlWidget(this);
    if (map_ && map_->view()) {
        w->updateFromView(*map_->view());
        connect(map_->view(), &View::viewChanged, w,
                [this, w]() { if (map_ && map_->view()) w->updateFromView(*map_->view()); });
        connect(w, &RotateControlWidget::resetRequested, this, [this]() {
            if (map_ && map_->view()) {
                map_->view()->setRotation(0.0);
                map_->view()->setPitch(0.0);
            }
        });
    }
    if (!addControlWidget(w, position, QStringLiteral("rotate-control"))) {
        delete w;
        return nullptr;
    }
    return w;
}

MousePositionWidget* MapWidget::addMousePositionControl(ControlPosition position)
{
    auto* w = new MousePositionWidget(this);
    connect(this, &MapWidget::cursorGeoMoved, w,
            [w](double lon, double lat, double elev) { w->setCoordinate(lon, lat, elev); });
    if (!addControlWidget(w, position, QStringLiteral("mouse-position-control"))) {
        delete w;
        return nullptr;
    }
    return w;
}

AttributionWidget* MapWidget::addAttributionControl(ControlPosition position)
{
    auto* w = new AttributionWidget(this);
    w->setAutoCollapse(true);
    w->addAttribution(QStringLiteral("MapLiteQt Demo"));
    if (!addControlWidget(w, position, QStringLiteral("attribution-control"))) {
        delete w;
        return nullptr;
    }
    return w;
}

LegendWidget* MapWidget::addLegendControl(ControlPosition position)
{
    auto* w = new LegendWidget(this);
    if (!addControlWidget(w, position, QStringLiteral("legend-control"))) {
        delete w;
        return nullptr;
    }
    return w;
}

OverviewMapWidget* MapWidget::addOverviewMapControl(ControlPosition position)
{
    auto* w = new OverviewMapWidget(this);
    if (map_ && map_->view()) {
        auto refresh = [this, w]() {
            if (!map_ || !map_->view()) {
                return;
            }
            Extent world = Extent::world3857();
            const proj::Projection info =
                proj::ProjectionRegistry::instance().get(map_->view()->projectionCode());
            if (info.extent().isValid()) {
                world = info.extent();
            }
            w->setWorldExtent(world);
            w->setViewExtent(map_->view()->calculateExtent(std::max(1, width()),
                                                           std::max(1, height())));
        };
        refresh();
        connect(map_->view(), &View::viewChanged, w, refresh);
        connect(w, &OverviewMapWidget::viewCenterRequested, w, [this](double x, double y) {
            if (map_ && map_->view()) {
                map_->view()->setCenter(Coordinate(x, y));
            }
        });
    }
    if (!addControlWidget(w, position, QStringLiteral("overview-map-control"))) {
        delete w;
        return nullptr;
    }
    return w;
}

QWidget* MapWidget::addFullscreenControl(ControlPosition position)
{
    auto* button = new QToolButton(this);
    button->setAutoRaise(true);
    button->setText(QStringLiteral("⛶"));
    button->setToolTip(QStringLiteral("全屏 / 退出全屏"));
    button->setAccessibleName(QStringLiteral("全屏"));
    connect(button, &QToolButton::clicked, this, &MapWidget::toggleFullScreen);
    if (!addControlWidget(button, position, QStringLiteral("fullscreen-control"))) {
        delete button;
        return nullptr;
    }
    return button;
}

void MapWidget::toggleFullScreen()
{
    if (isFullScreen()) {
        showNormal();
    } else {
        showFullScreen();
    }
}

bool MapWidget::isMapFullScreen() const
{
    return isFullScreen();
}

void MapWidget::updateGeolocation(double lonDeg, double latDeg, double accuracyMeters,
                                  double headingDeg, bool visible)
{
    if (!map_ || !map_->view() || !std::isfinite(lonDeg) || !std::isfinite(latDeg)) {
        return;
    }
    const QString id = QStringLiteral("geolocation-marker");
    Coordinate p = proj::transform(Coordinate(lonDeg, latDeg), QStringLiteral("EPSG:4326"),
                                   map_->view()->projectionCode());
    if (!p.isFinite()) {
        return;
    }
    QWidget* marker = overlayWidget(id);
    if (!marker) {
        auto* label = new QLabel(QStringLiteral("◎"), this);
        label->setStyleSheet(QStringLiteral(
            "QLabel { color: #1565c0; font-size: 20px; font-weight: bold;"
            " background: rgba(255,255,255,210); border: 2px solid #1565c0;"
            " border-radius: 12px; padding: 2px 4px; }"));
        label->adjustSize();
        marker = label;
        if (!addOverlayWidget(id, marker, p, OverlayPositioning::CenterCenter)) {
            return;
        }
    } else {
        setOverlayPosition(id, p);
    }
    marker->setToolTip(QStringLiteral("定位: Lon %1 Lat %2%3%4")
                           .arg(lonDeg, 0, 'f', 5).arg(latDeg, 0, 'f', 5)
                           .arg(accuracyMeters > 0.0
                                    ? QStringLiteral(" 精度 %1 m").arg(accuracyMeters, 0, 'f', 1)
                                    : QString())
                           .arg(std::isfinite(headingDeg)
                                    ? QStringLiteral(" 朝向 %1°").arg(headingDeg, 0, 'f', 0)
                                    : QString()));
    if (visible) {
        if (auto ov = map_->overlayById(id)) {
            ov->setVisible(true);
        }
        marker->show();
    } else {
        hideOverlay(id);
    }
    updateOverlayWidgets();
}

// ---------------------------------------------------------------------------
// Image layer helpers (REQ-RAS-01)
// ---------------------------------------------------------------------------

QString MapWidget::addImageLayer(const QImage& image, const Extent& extent,
                                 const QString& sourceProjection, double opacity,
                                 const QString& layerId)
{
    if (!map_ || image.isNull() || !extent.isValid() || extent.isEmpty()) {
        return QString();
    }
    const QString id = layerId.trimmed().isEmpty()
        ? QStringLiteral("image-layer-%1").arg(map_->layerCount() + 1) : layerId.trimmed();
    map_->removeLayer(id);
    auto* src = new source::ImageTileSource(this);
    src->setImage(image);
    src->setExtent(extent);
    src->setSourceProjection(sourceProjection);
    src->setPixelRatio(effectivePixelRatio());
    auto layer = std::make_shared<layer::TileLayer>();
    layer->setId(id);
    layer->setName(QStringLiteral("影像图层"));
    layer->setTileSource(src);
    layer->setOpacity(opacity);
    layer->setZIndex(2);
    map_->addLayer(layer);
    map_->setViewportSize(width(), height());
    requestRender();
    return id;
}

QString MapWidget::addImageFileLayer(const QString& path, const Extent& extent,
                                     const QString& sourceProjection, double opacity,
                                     const QString& layerId)
{
    QImage img(path);
    if (img.isNull()) {
        return QString();
    }
    return addImageLayer(img, extent, sourceProjection, opacity, layerId);
}

QString MapWidget::addWmsLayer(const QString& url, const QVariantMap& params, double opacity,
                               const QString& layerId)
{
    if (!map_ || url.trimmed().isEmpty()) {
        return QString();
    }
    const QString id = layerId.trimmed().isEmpty()
        ? QStringLiteral("wms-layer-%1").arg(map_->layerCount() + 1) : layerId.trimmed();
    map_->removeLayer(id);
    auto wms = std::make_shared<source::TileWMSSource>();
    wms->setUrl(url.trimmed());
    wms->setParams(params);
    const proj::Projection merc =
        proj::ProjectionRegistry::instance().get(QStringLiteral("EPSG:3857"));
    auto* src = new source::XYZTileSource(this);
    src->setTileUrlBuilder([wms, merc](const TileCoord& coord) {
        return wms->getTileUrl(coord, merc, 256);
    });
    src->setUrlTemplate(url.trimmed());
    // setUrlTemplate resets builder? it doesn't clear urlBuilder_, but reset source state; re-set after.
    src->setTileUrlBuilder([wms, merc](const TileCoord& coord) {
        return wms->getTileUrl(coord, merc, 256);
    });
    auto layer = std::make_shared<layer::TileLayer>();
    layer->setId(id);
    layer->setName(QStringLiteral("WMS 图层"));
    layer->setTileSource(src);
    layer->setOpacity(opacity);
    layer->setZIndex(3);
    map_->addLayer(layer);
    requestRender();
    return id;
}

void MapWidget::setDeviceOrientation(double headingDeg)
{
    if (!map_ || !map_->view() || !std::isfinite(headingDeg)) {
        return;
    }
    // 设备朝向以北为 0° 顺时针；地图 rotation 为逆时针正方向，故取负。
    const double rad = -headingDeg * proj::kPi / 180.0;
    map_->view()->setRotation(rad);
}

void MapWidget::dragEnterEvent(QDragEnterEvent* event)
{
    if (event && event->mimeData()
        && (event->mimeData()->hasUrls() || event->mimeData()->hasText())) {
        event->acceptProposedAction();
    } else {
        QOpenGLWidget::dragEnterEvent(event);
    }
}

void MapWidget::dropEvent(QDropEvent* event)
{
    if (!event || !event->mimeData()) {
        return;
    }
    const QMimeData* mime = event->mimeData();
    QString path;
    if (mime->hasUrls()) {
        for (const QUrl& url : mime->urls()) {
            if (url.isLocalFile()) {
                path = url.toLocalFile();
                break;
            }
        }
    }
    if (path.isEmpty()) {
        const QString text = mime->text().trimmed();
        if (!text.isEmpty()) {
            // Inline GeoJSON / WKT text drop.
            format::GeoJsonFormat geo;
            format::GeoJsonReadOptions opt;
            opt.dataProjection = QStringLiteral("EPSG:4326");
            opt.featureProjection = map_->view()->projectionCode();
            auto features = geo.readFeatures(text, opt);
            if (features.isEmpty()) {
                format::WktFormat wkt;
                format::WktReadOptions wopt;
                wopt.dataProjection = QStringLiteral("EPSG:4326");
                wopt.featureProjection = map_->view()->projectionCode();
                if (auto g = wkt.readGeometry(text, wopt)) {
                    features.append(std::make_shared<Feature>(QStringLiteral("wkt-drop"), g));
                }
            }
            if (!features.isEmpty()) {
                vectorSource_->addFeatures(features);
                emit fileDropped(QStringLiteral("<text>"));
                event->acceptProposedAction();
                requestRender();
            } else {
                emit fileDropFailed(QStringLiteral("<text>"), QStringLiteral("无法解析拖放文本"));
            }
        }
        return;
    }

    const QFileInfo fi(path);
    const QString suffix = fi.suffix().toLower();
    QVector<std::shared_ptr<Feature>> features;
    QString error;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("无法打开文件: %1").arg(path);
    } else {
        const QByteArray data = file.readAll();
        format::VectorReadOptions vopt;
        vopt.dataProjection = QStringLiteral("EPSG:4326");
        vopt.featureProjection = map_->view()->projectionCode();
        if (suffix == QStringLiteral("geojson") || suffix == QStringLiteral("json")) {
            format::GeoJsonFormat geo;
            format::GeoJsonReadOptions opt;
            opt.dataProjection = vopt.dataProjection;
            opt.featureProjection = vopt.featureProjection;
            features = geo.readFeatures(data, opt);
        } else if (suffix == QStringLiteral("kml")) {
            features = format::KmlFormat().readFeatures(data, vopt);
        } else if (suffix == QStringLiteral("gpx")) {
            features = format::GpxFormat().readFeatures(data, vopt);
        } else if (suffix == QStringLiteral("igc")) {
            features = format::IgcFormat().readFeatures(data, vopt);
        } else if (suffix == QStringLiteral("osm") || suffix == QStringLiteral("xml")) {
            features = format::OsmXmlFormat().readFeatures(data, vopt);
        } else if (suffix == QStringLiteral("topojson")) {
            features = format::TopoJsonFormat().readFeatures(data, vopt);
        } else if (suffix == QStringLiteral("wkt")) {
            format::WktFormat wkt;
            format::WktReadOptions wopt;
            wopt.dataProjection = vopt.dataProjection;
            wopt.featureProjection = vopt.featureProjection;
            if (auto g = wkt.readGeometry(QString::fromUtf8(data), wopt)) {
                features.append(std::make_shared<Feature>(QStringLiteral("wkt-file"), g));
            }
        } else if (suffix == QStringLiteral("wkb")) {
            features = format::WkbFormat().readFeatures(data, vopt);
        } else {
            error = QStringLiteral("不支持的文件类型: .%1").arg(suffix);
        }
        if (error.isEmpty() && features.isEmpty()) {
            error = QStringLiteral("未解析到要素");
        }
    }
    if (!error.isEmpty()) {
        emit fileDropFailed(path, error);
        return;
    }
    vectorSource_->addFeatures(features);
    emit fileDropped(path);
    map_->setViewportSize(width(), height());
    event->acceptProposedAction();
    requestRender();
}

// ---------------------------------------------------------------------------
// LAYER-03: canvas tile layer / custom layer renderer / grid debug
// ---------------------------------------------------------------------------

QString MapWidget::addCanvasTileLayer(const QString& layerId, CanvasTileFunction fn,
                                      double opacity, int zIndex)
{
    if (!map_ || !fn) {
        return QString();
    }
    const QString id = layerId.trimmed().isEmpty()
        ? QStringLiteral("canvas-layer-%1").arg(map_->layerCount() + 1) : layerId.trimmed();
    map_->removeLayer(id);
    auto* src = new source::CanvasTileSource(this);
    src->setRenderFunction(fn);
    src->setPixelRatio(effectivePixelRatio());
    auto layer = std::make_shared<layer::TileLayer>();
    layer->setId(id);
    layer->setName(QStringLiteral("Canvas 瓦片图层"));
    layer->setTileSource(src);
    layer->setOpacity(opacity);
    layer->setZIndex(zIndex);
    map_->addLayer(layer);
    requestRender();
    return id;
}

bool MapWidget::setCustomLayerRenderer(const QString& id, CustomLayerRenderer renderer)
{
    if (id.isEmpty() || !renderer) {
        return false;
    }
    customLayerRenderers_.insert(id, std::move(renderer));
    requestRender();
    return true;
}

bool MapWidget::removeCustomLayerRenderer(const QString& id)
{
    const bool removed = customLayerRenderers_.remove(id) > 0;
    if (removed) requestRender();
    return removed;
}

void MapWidget::setTileGridDebugEnabled(bool enabled)
{
    if (gridDebugEnabled_ == enabled) return;
    gridDebugEnabled_ = enabled;
    requestRender();
}

// ---------------------------------------------------------------------------
// LAYER-02: clipping / swipe / magnifier
// ---------------------------------------------------------------------------

bool MapWidget::setLayerViewportClip(const QString& layerId, const QRectF& normalizedClip)
{
    if (!map_) return false;
    auto layer = map_->layerById(layerId);
    if (!layer) return false;
    layer->setViewportClip(normalizedClip);
    requestRender();
    return true;
}

bool MapWidget::setLayerSwipe(const QString& layerId, double fraction, Qt::Orientation orientation)
{
    const double f = std::clamp(fraction, 0.0, 1.0);
    if (orientation == Qt::Vertical) {
        return setLayerViewportClip(layerId, QRectF(0.0, 0.0, f, 1.0));
    }
    return setLayerViewportClip(layerId, QRectF(0.0, 0.0, 1.0, f));
}

bool MapWidget::setLayerClipGeometry(const QString& layerId, std::shared_ptr<geom::Geometry> clip)
{
    if (!map_) return false;
    auto layer = map_->layerById(layerId);
    if (!layer) return false;
    layer->setClipGeometry(std::move(clip));
    requestRender();
    return true;
}

bool MapWidget::setLayerExtentLimit(const QString& layerId, const Extent& extent)
{
    if (!map_) return false;
    auto layer = map_->layerById(layerId);
    if (!layer) return false;
    layer->setExtentLimit(extent);
    requestRender();
    return true;
}

bool MapWidget::clearLayerClipping(const QString& layerId)
{
    if (!map_) return false;
    auto layer = map_->layerById(layerId);
    if (!layer) return false;
    layer->clearViewportClip();
    layer->clearClipGeometry();
    layer->clearExtentLimit();
    requestRender();
    return true;
}

bool MapWidget::setMagnifierEnabled(bool enabled)
{
    if (magnifierEnabled_ == enabled) {
        return true;
    }
    magnifierEnabled_ = enabled;
    if (!enabled) {
        if (magnifierTimer_) {
            magnifierTimer_->stop();
        }
        if (magnifierWidget_) {
            magnifierWidget_->hide();
            magnifierWidget_->deleteLater();
            magnifierWidget_ = nullptr;
        }
        return true;
    }
    auto* overlay = new QLabel(this);
    overlay->setAttribute(Qt::WA_TranslucentBackground, true);
    overlay->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    overlay->setAlignment(Qt::AlignCenter);
    const int side = static_cast<int>(std::lround(magnifierRadius_ * 2.0));
    overlay->setFixedSize(side, side);
    overlay->setGeometry(0, 0, side, side);
    magnifierWidget_ = overlay;
    connect(overlay, &QObject::destroyed, this, [this]() { magnifierWidget_ = nullptr; });
    overlay->show();
    if (!magnifierTimer_) {
        magnifierTimer_ = new QTimer(this);
        magnifierTimer_->setInterval(150);
        connect(magnifierTimer_, &QTimer::timeout, this, &MapWidget::refreshMagnifier);
    }
    magnifierTimer_->start();
    refreshMagnifier();
    return true;
}

void MapWidget::setMagnifierCenter(const QPointF& pixel)
{
    magnifierCenter_ = pixel;
    if (magnifierEnabled_) {
        refreshMagnifier();
    }
}

void MapWidget::setMagnifierOptions(double radiusPx, double zoomFactor)
{
    magnifierRadius_ = std::clamp(radiusPx, 30.0, 400.0);
    magnifierZoom_ = std::clamp(zoomFactor, 1.25, 8.0);
    if (magnifierWidget_) {
        const int side = static_cast<int>(std::lround(magnifierRadius_ * 2.0));
        magnifierWidget_->setFixedSize(side, side);
        if (auto* label = qobject_cast<QLabel*>(magnifierWidget_)) {
            label->setPixmap(QPixmap());
        }
    }
    if (magnifierEnabled_) {
        refreshMagnifier();
    }
}

void MapWidget::refreshMagnifier()
{
    if (!magnifierEnabled_ || !magnifierWidget_) {
        return;
    }
    const QImage snap = grabFramebuffer();
    const int side = static_cast<int>(std::lround(magnifierRadius_ * 2.0));
    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(QColor(0, 0, 0, 110));
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addEllipse(QRectF(0, 0, side, side).adjusted(3, 3, -3, -3));
    p.setClipPath(clip);
    if (!snap.isNull() && snap.width() > 0 && snap.height() > 0) {
        const double scaleX = static_cast<double>(snap.width()) / std::max(1, width());
        const double scaleY = static_cast<double>(snap.height()) / std::max(1, height());
        const QPointF c = magnifierCenter_.isNull()
            ? QPointF(width() * 0.5, height() * 0.5) : magnifierCenter_;
        const double srcW = side / magnifierZoom_ * scaleX;
        const double srcH = side / magnifierZoom_ * scaleY;
        const QRectF srcRect(c.x() * scaleX - srcW * 0.5, c.y() * scaleY - srcH * 0.5, srcW, srcH);
        p.drawImage(QRectF(0, 0, side, side), snap, srcRect);
    } else {
        p.fillRect(QRectF(0, 0, side, side), QColor(30, 40, 60, 200));
        p.setPen(Qt::white);
        p.drawText(QRectF(0, 0, side, side), Qt::AlignCenter,
                   QStringLiteral("放大镜 %1x").arg(magnifierZoom_, 0, 'f', 1));
    }
    p.setClipping(false);
    p.setPen(QPen(QColor(255, 255, 255, 230), 2.5));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(1.5, 1.5, side - 3.0, side - 3.0));
    p.end();
    if (auto* label = qobject_cast<QLabel*>(magnifierWidget_)) {
        label->setPixmap(QPixmap::fromImage(out));
        label->setMask(QRegion(0, 0, side, side, QRegion::Ellipse));
    }
    const double cx = magnifierCenter_.x() - side * 0.5;
    const double cy = magnifierCenter_.y() - side * 0.5;
    magnifierWidget_->move(static_cast<int>(std::lround(cx)), static_cast<int>(std::lround(cy)));
    magnifierWidget_->update();
}

QString MapWidget::accessibleSummary() const
{
    if (!map_) return QStringLiteral("地图未初始化");
    QStringList parts;
    const View* v = map_->view();
    if (v) {
        const Coordinate ll = proj::transform(v->center(), v->projectionCode(),
                                              QStringLiteral("EPSG:4326"));
        parts.append(QStringLiteral("投影 %1，缩放 %2，中心经度 %3 纬度 %4")
                         .arg(v->projectionCode()).arg(v->zoom(), 0, 'f', 2)
                         .arg(ll.x, 0, 'f', 4).arg(ll.y, 0, 'f', 4));
    }
    parts.append(QStringLiteral("图层 %1 个").arg(map_->layerCount()));
    int features = 0;
    if (vectorSource_) features += vectorSource_->count();
    parts.append(QStringLiteral("矢量要素 %1 个").arg(features));
    if (const auto* w = scaleLineWidget_) {
        parts.append(QStringLiteral("比例尺 %1").arg(w->result().label));
    }
    return parts.join(QStringLiteral("，"));
}

} // namespace qt
} // namespace maplite
