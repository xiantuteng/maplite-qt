#pragma once

#include "maplite/core/Map.h"
#include "maplite/core/Types.h"
#include "maplite/qt/FrameRateMonitor.h"
#include "maplite/render/MapCamera.h"
#include "maplite/render/MapRenderer.h"
#include "maplite/source/XYZTileSource.h"

#include <QCache>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QOpenGLWidget>
#include <QOpenGLFunctions_3_3_Core>
#include <QTimer>
#include <memory>

namespace maplite {
namespace source {
class OnlineTerrainSource;
class VectorSource;
}
namespace qt {

class MapWidget : public QOpenGLWidget {
    Q_OBJECT
    Q_PROPERTY(maplite::ViewMode viewMode READ viewMode WRITE setViewMode NOTIFY modeChanged)
    Q_PROPERTY(double centerLon READ centerLon WRITE setCenterLon NOTIFY viewChanged)
    Q_PROPERTY(double centerLat READ centerLat WRITE setCenterLat NOTIFY viewChanged)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY viewChanged)
    Q_PROPERTY(double rotationDeg READ rotationDeg WRITE setRotationDeg NOTIFY viewChanged)
    Q_PROPERTY(double pitchDeg READ pitchDeg WRITE setPitchDeg NOTIFY viewChanged)
    Q_PROPERTY(double verticalExaggeration READ verticalExaggeration WRITE setVerticalExaggeration NOTIFY viewChanged)
    Q_PROPERTY(bool tilePreviewEnabled READ tilePreviewEnabled WRITE setTilePreviewEnabled)
    Q_PROPERTY(bool inertiaEnabled READ inertiaEnabled WRITE setInertiaEnabled)
    Q_PROPERTY(int displayScalePercent READ displayScalePercent WRITE setDisplayScalePercent)
    Q_PROPERTY(bool screenSpaceLabelsEnabled READ screenSpaceLabelsEnabled WRITE setScreenSpaceLabelsEnabled)
    Q_PROPERTY(bool scaleLineEnabled READ scaleLineEnabled WRITE setScaleLineEnabled)
    Q_PROPERTY(bool fpsDisplayEnabled READ fpsDisplayEnabled WRITE setFpsDisplayEnabled)
public:
    /** 用户可选的界面显示倍率；Auto 跟随系统设备像素比。 */
    enum class DisplayScaleMode {
        Auto = 0,
        Percent100 = 100,
        Percent125 = 125,
        Percent150 = 150,
        Percent200 = 200,
    };
    Q_ENUM(DisplayScaleMode)
    explicit MapWidget(QWidget* parent = nullptr);
    ~MapWidget() override;

    Map* map() const { return map_; }
    render::MapCamera* camera() { return &camera_; }
    render::MapRenderer* renderer() { return &renderer_; }
    source::XYZTileSource* baseMapSource() const { return baseMap_; }
    source::VectorSource* demoVectorSource() const { return vectorSource_; }
    source::OnlineTerrainSource* onlineTerrainSource() const { return onlineTerrain_.get(); }

    ViewMode viewMode() const;
    void setViewMode(ViewMode mode);

    double centerLon() const;
    void setCenterLon(double lon);
    double centerLat() const;
    void setCenterLat(double lat);
    double zoom() const;
    void setZoom(double z);
    double rotationDeg() const;
    void setRotationDeg(double deg);
    double pitchDeg() const;
    void setPitchDeg(double deg);
    double verticalExaggeration() const { return verticalExaggeration_; }
    void setVerticalExaggeration(double v);

    bool tilePreviewEnabled() const;
    void setTilePreviewEnabled(bool enabled);
    int tileFadeDurationMs() const;
    void setTileFadeDurationMs(int ms);

    bool diskCacheEnabled() const;
    void setDiskCacheEnabled(bool enabled);
    QString tileCacheDirectory() const;
    void setTileCacheDirectory(const QString& dir);

    bool inertiaEnabled() const { return inertiaEnabled_; }
    void setInertiaEnabled(bool enabled);
    bool isAnimating() const { return inertiaActive_ || flyActive_; }

    /** 显示倍率（0=Auto，或 100/125/150/200 百分比）。 */
    void setDisplayScaleMode(DisplayScaleMode mode);
    DisplayScaleMode displayScaleMode() const { return displayScaleMode_; }
    void setDisplayScalePercent(int percent);
    int displayScalePercent() const { return static_cast<int>(displayScaleMode_); }
    /** 界面逻辑缩放倍数（Auto=1.0，125=1.25 ...）。 */
    double userDisplayScale() const;
    /** 物理像素比 = devicePixelRatio × 用户显示倍率，限制在 [1, 4]。 */
    double effectivePixelRatio() const;
    /** 文字倍率（用于 MVT / 占位瓦片字号）。 */
    double effectiveLabelScale() const;
    double devicePixelRatio() const;
    /** 是否启用屏幕空间矢量文字标签（由 QPainter 绘制，高分屏下保持清晰）。 */
    bool screenSpaceLabelsEnabled() const;
    void setScreenSpaceLabelsEnabled(bool enabled);
    bool scaleLineEnabled() const { return scaleLineEnabled_; }
    void setScaleLineEnabled(bool enabled);
    /** 是否在地图视图右上角显示当前帧率与帧率曲线。 */
    bool fpsDisplayEnabled() const { return fpsDisplayEnabled_; }
    void setFpsDisplayEnabled(bool enabled);
    /** 最近一次渲染的平滑帧率（FPS）；尚未采样时为 0。 */
    double currentFps() const { return frameRateMonitor_.currentFps(); }
    /** 最近一次渲染的帧耗时（毫秒）；尚未采样时为 0。 */
    double currentFrameTimeMs() const { return frameRateMonitor_.frameTimeMs(); }
    /** 帧率曲线历史数据（最新样本在末尾，最多 kDefaultHistorySize 条）。 */
    const QVector<float>& fpsHistory() const { return frameRateMonitor_.history(); }

    bool starFieldEnabled() const;
    void setStarFieldEnabled(bool enabled);
    bool starFieldInteractive() const;
    void setStarFieldInteractive(bool enabled);

    bool onlineTerrainEnabled() const;
    void setOnlineTerrainEnabled(bool enabled);
    void setOnlineTerrainUrlTemplate(const QString& urlTemplate);

public slots:
    void toggleViewMode();
    void zoomIn();
    void zoomOut();
    void flyTo(double lon, double lat, double zoom, double pitchDeg = 45.0);
    /** Smoothly animate flight from the current view (A) to the target view (B). */
    void flyToAnimated(double lon, double lat, double zoom, double pitchDeg = 45.0,
                       int durationMs = 1500);
    void stopAnimations();
    void fitExtent(double minLon, double minLat, double maxLon, double maxLat);
    void setBaseMapPreset(int preset);
    bool loadTerrainFile(const QString& path);
    bool loadModelFile(const QString& path, double lon, double lat);
    bool loadGeoJsonFile(const QString& path);
    void setProjectionCode(const QString& code);

signals:
    void viewChanged();
    void modeChanged(maplite::ViewMode mode);
    void cursorGeoMoved(double lon, double lat, double elev);
    void mapClicked(double lon, double lat, double elev);
    void featureClicked(const QString& featureId);
    void modelClicked(const QString& modelId);
    void terrainLoaded(const QString& path);
    void onlineTerrainChanged(bool enabled);
    void modelLoaded(const QString& id, const QString& path);
    void flyFinished();
    void celestialHovered(const QString& id, const QString& name, const QString& info);
    void celestialClicked(const QString& id, const QString& name, const QString& info);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void syncCamera();
    void syncRendererSources();
    void applyDisplayOptions(bool force = false);
    void updateTileTextureBudget();
    double tileZoomBiasForSource() const;
    void drawVectorFeatures();
    bool hasActiveDrawPreview() const;
    void drawScreenLabels();
    void drawScaleLineHud();
    void drawFpsHud();
    bool dispatchInteractionsPointerDown(const QPointF& pixel, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    bool dispatchInteractionsPointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers);
    bool dispatchInteractionsPointerUp(const QPointF& pixel, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    float sampleElevation(double lon, double lat) const;
    void onAnimationTick();
    void ensureAnimTimerRunning();

    Map* map_ = nullptr;
    bool scaleLineEnabled_ = false;
    bool fpsDisplayEnabled_ = true;
    FrameRateMonitor frameRateMonitor_;
    QElapsedTimer frameClock_;
    render::MapCamera camera_;
    render::MapRenderer renderer_;
    source::XYZTileSource* baseMap_ = nullptr;
    source::VectorSource* vectorSource_ = nullptr;
    std::shared_ptr<source::TerrainSource> terrain_;
    std::shared_ptr<source::OnlineTerrainSource> onlineTerrain_;
    bool onlineTerrainEnabled_ = false;
    QTimer terrainRepaintTimer_;
    double verticalExaggeration_ = 1.5;
    DisplayScaleMode displayScaleMode_ = DisplayScaleMode::Auto;
    qreal lastEffectivePixelRatio_ = -1.0;
    bool glReady_ = false;
    bool tileTexturesDirty_ = false;
    bool fadeRepaintScheduled_ = false;
    struct PendingTile {
        TileCoord coord;
        QImage image;
    };
    QHash<QString, PendingTile> pendingTileTextures_;
    QCache<QString, QImage> labelImageCache_;
    int labelCacheFontPixels_ = 0;
    qreal labelCacheDpr_ = 0.0;
    QPointF lastMouse_;
    bool dragging_ = false;
    bool rotating_ = false;
    bool inertiaEnabled_ = true;
    bool inertiaActive_ = false;
    double cameraElevation_ = 0.0; // 倾斜 2D 相机离地高度；拖拽/惯性期间冻结，空闲时平滑逼近
    double dragGroundZ_ = 0.0;     // 本次拖拽锁定的地面拾取高度，避免拖动中平面抖动
    bool elevationSettleScheduled_ = false;
    double inertiaVelX_ = 0.0;
    double inertiaVelY_ = 0.0;
    QElapsedTimer dragTimer_;

    bool flyActive_ = false;
    Coordinate flyStartCenter_;
    Coordinate flyTargetCenter_;
    double flyStartZoom_ = 0.0;
    double flyTargetZoom_ = 0.0;
    double flyStartPitch_ = 0.0;
    double flyTargetPitch_ = 0.0;
    double flyZoomDip_ = 0.0;
    int flyDurationMs_ = 1500;
    QElapsedTimer flyTimer_;

    QTimer animTimer_;
    QElapsedTimer animTickTimer_;
    QOpenGLFunctions_3_3_Core* gl_ = nullptr;
};

} // namespace qt
} // namespace maplite
