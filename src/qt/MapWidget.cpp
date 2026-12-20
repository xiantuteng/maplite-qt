#include "qtopenlayers/qt/MapWidget.h"

#include "qtopenlayers/core/Projection.h"
#include "qtopenlayers/feature/GeoJsonFormat.h"
#include "qtopenlayers/layer/BaseLayer.h"
#include "qtopenlayers/qt/QtCompat.h"
#include "qtopenlayers/source/ModelLoader.h"
#include "qtopenlayers/source/TerrainSource.h"
#include "qtopenlayers/source/VectorSource.h"

#include <QFile>
#include <QFileInfo>
#include <QMouseEvent>
#include <QSurfaceFormat>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace ol {
namespace qt {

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

    map_ = new Map(this);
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
    connect(baseMap_, &source::XYZTileSource::tileReady, this, [this](TileCoord coord, QImage img) {
        const QString key = QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
        pendingTileTextures_.insert(key, PendingTile{coord, img});
        update();
    });

    animTimer_.setInterval(16);
    connect(&animTimer_, &QTimer::timeout, this, &MapWidget::onAnimationTick);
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
    return proj::toLonLat(map_->view()->center()).x;
}

void MapWidget::setCenterLon(double lon)
{
    Coordinate ll = proj::toLonLat(map_->view()->center());
    ll.x = lon;
    map_->view()->setCenter(proj::fromLonLat(ll));
}

double MapWidget::centerLat() const
{
    return proj::toLonLat(map_->view()->center()).y;
}

void MapWidget::setCenterLat(double lat)
{
    Coordinate ll = proj::toLonLat(map_->view()->center());
    ll.y = lat;
    map_->view()->setCenter(proj::fromLonLat(ll));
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
        inertiaActive_ = false;
        inertiaVelX_ = 0.0;
        inertiaVelY_ = 0.0;
        if (!flyActive_) {
            animTimer_.stop();
        }
    }
}

void MapWidget::stopAnimations()
{
    inertiaActive_ = false;
    inertiaVelX_ = 0.0;
    inertiaVelY_ = 0.0;
    flyActive_ = false;
    animTimer_.stop();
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
        }
    }

    if (!flyActive_ && !inertiaActive_) {
        animTimer_.stop();
    }
}

void MapWidget::flyTo(double lon, double lat, double z, double pitch)
{
    stopAnimations();
    map_->view()->setCenter(proj::fromLonLat(lon, lat));
    map_->view()->setZoom(z);
    if (viewMode() == ViewMode::Mode3D) {
        map_->view()->setPitch(pitch);
    }
}

void MapWidget::flyToAnimated(double lon, double lat, double z, double pitch, int durationMs)
{
    stopAnimations();
    const Coordinate target = proj::fromLonLat(lon, lat);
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
    const Coordinate a = proj::fromLonLat(minLon, minLat);
    const Coordinate b = proj::fromLonLat(maxLon, maxLat);
    map_->view()->fitExtent(Extent(std::min(a.x, b.x), std::min(a.y, b.y),
                                   std::max(a.x, b.x), std::max(a.y, b.y)),
                            std::max(1, width()), std::max(1, height()), 32.0);
}

void MapWidget::setBaseMapPreset(int preset)
{
    baseMap_->setPreset(static_cast<source::BaseMapPreset>(preset));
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
#if defined(QTOL_HAVE_GDAL) && QTOL_HAVE_GDAL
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
    renderer_.setTerrainSource(terrain_);
    emit terrainLoaded(path);
    update();
    return true;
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
    if (gl_) {
        const qreal dpr = devicePixelRatioF();
        gl_->glViewport(0, 0, static_cast<GLsizei>(w * dpr), static_cast<GLsizei>(h * dpr));
    }
}

void MapWidget::syncCamera()
{
    camera_.setViewportSize(size());
    const Coordinate ll = proj::toLonLat(map_->view()->center());
    const double elev = sampleElevation(ll.x, ll.y) * verticalExaggeration_;
    camera_.updateFromView(*map_->view(), elev);
}

void MapWidget::paintGL()
{
    if (!glReady_ || !gl_) {
        return;
    }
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
    syncRendererSources();
    renderer_.render(*map_, camera_);
    if (renderer_.hasActiveTileFades() && !fadeRepaintScheduled_) {
        fadeRepaintScheduled_ = true;
        QTimer::singleShot(16, this, [this]() {
            fadeRepaintScheduled_ = false;
            update();
        });
    }
}

void MapWidget::mousePressEvent(QMouseEvent* event)
{
    stopAnimations();
    lastMouse_ = mousePos(event);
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
    const Coordinate g = camera_.screenToGround(lastMouse_.x(), lastMouse_.y());
    const Coordinate ll = proj::toLonLat(g);
    const float elev = sampleElevation(ll.x, ll.y);
    emit mapClicked(ll.x, ll.y, elev);

    const render::Ray ray = camera_.screenToRay(lastMouse_.x(), lastMouse_.y());
    const QString modelId = renderer_.pickModel(ray);
    if (!modelId.isEmpty()) {
        emit modelClicked(modelId);
    }

    // Nearest vector feature hit in screen space (point/line/polygon centroid proxy).
    if (vectorSource_) {
        QString bestId;
        double bestDist2 = 12.0 * 12.0; // px^2 threshold
        for (const auto& feat : vectorSource_->features()) {
            if (!feat || !feat->geometry()) {
                continue;
            }
            Extent ext = feat->geometry()->extent();
            if (!ext.isValid()) {
                continue;
            }
            const Coordinate centerMerc = ext.center();
            const Coordinate local(centerMerc.x - camera_.origin().x,
                                   centerMerc.y - camera_.origin().y, 0.0);
            const QMatrix4x4 mvp = camera_.viewProjection();
            const QVector3D clip = mvp.map(QVector3D(static_cast<float>(local.x),
                                                    static_cast<float>(local.y), 0.f));
            if (clip.z() < -1.f || clip.z() > 1.f) {
                continue;
            }
            const double sx = (clip.x() * 0.5 + 0.5) * width();
            const double sy = (1.0 - (clip.y() * 0.5 + 0.5)) * height();
            const double dx = sx - lastMouse_.x();
            const double dy = sy - lastMouse_.y();
            const double d2 = dx * dx + dy * dy;
            if (d2 < bestDist2) {
                bestDist2 = d2;
                bestId = feat->id();
            }
        }
        if (!bestId.isEmpty()) {
            emit featureClicked(bestId);
        }
    }
}

void MapWidget::mouseMoveEvent(QMouseEvent* event)
{
    const QPointF p = mousePos(event);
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
        const Coordinate a = camera_.screenToGround(lastMouse_.x(), lastMouse_.y());
        const Coordinate b = camera_.screenToGround(p.x(), p.y());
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
    const Coordinate g = camera_.screenToGround(p.x(), p.y());
    const Coordinate ll = proj::toLonLat(g);
    emit cursorGeoMoved(ll.x, ll.y, sampleElevation(ll.x, ll.y));
}

void MapWidget::mouseReleaseEvent(QMouseEvent* event)
{
    Q_UNUSED(event);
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
} // namespace ol
