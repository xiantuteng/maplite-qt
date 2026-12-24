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
#include <QSet>
#include <QImage>
#include <QJsonObject>
#include <QPainter>
#include <QStringList>
#include <QOpenGLWidget>
#include <QOpenGLFunctions_3_3_Core>
#include <QTimer>
#include <QVector>
#include <memory>

namespace maplite {
namespace geom { class Geometry; }
namespace source {
class OnlineTerrainSource;
class VectorSource;
class Tile3DSource;
class TileSource;
}
namespace qt {

class ControlHost;
class ScaleLineWidget;
class ZoomSliderWidget;
class RotateControlWidget;
class MousePositionWidget;
class AttributionWidget;
class LegendWidget;
class OverviewMapWidget;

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
    /** 按 Map 图层栈（含 LayerGroup 递归）编译出的瓦片图层渲染配置。 */
    QVector<render::MapRenderer::TileLayerConfig> tileLayerConfigs() const;
    /** 请求下一帧重绘：合并脏标记并按显示刷新节拍调度，至多每刷新周期绘制一次。 */
    void requestRender();
    /** 当前是否处于交互/动画降级状态（拖拽、惯性、飞行动画或停手后的短暂稳定窗口）。 */
    bool isMotionActive() const { return motionActive_; }

    // ---- 无障碍辅助（REQ-UI-05）------------------------------------------
    /** 可在状态栏/屏幕阅读器播报的地图摘要（视图、图层数、要素数）。 */
    QString accessibleSummary() const;
    /** 键盘平移/缩放交互开关（等价于 setKeyboardPanZoomEnabled）。 */
    void setKeyboardNavigationEnabled(bool enabled) { setKeyboardPanZoomEnabled(enabled); }

    // ---- Canvas / 数据瓦片 / 自定义图层 / 网格调试（REQ-LAYER-03）--------
    using CanvasTileFunction = std::function<QImage(const TileCoord&, int pixelSize)>;
    QString addCanvasTileLayer(const QString& layerId, CanvasTileFunction fn,
                               double opacity = 1.0, int zIndex = 2);
    using CustomLayerRenderer = std::function<void(QPainter&, const QSize&, const render::MapCamera&)>;
    bool setCustomLayerRenderer(const QString& id, CustomLayerRenderer renderer);
    bool removeCustomLayerRenderer(const QString& id);
    void setTileGridDebugEnabled(bool enabled);
    bool tileGridDebugEnabled() const { return gridDebugEnabled_; }

    // ---- 图层裁剪 / 卷帘 / 放大镜（REQ-LAYER-02）--------------------------
    bool setLayerViewportClip(const QString& layerId, const QRectF& normalizedClip);
    /** 卷帘：layerId 仅显示在分隔线左侧（vertical）或上方（horizontal）的比例 fraction∈[0,1]。 */
    bool setLayerSwipe(const QString& layerId, double fraction,
                       Qt::Orientation orientation = Qt::Vertical);
    bool setLayerClipGeometry(const QString& layerId, std::shared_ptr<geom::Geometry> clip);
    bool setLayerExtentLimit(const QString& layerId, const Extent& extent);
    bool clearLayerClipping(const QString& layerId);
    bool setMagnifierEnabled(bool enabled);
    bool magnifierEnabled() const { return magnifierEnabled_; }
    void setMagnifierCenter(const QPointF& pixel);
    QPointF magnifierCenter() const { return magnifierCenter_; }
    void setMagnifierOptions(double radiusPx, double zoomFactor);
    QWidget* magnifierWidget() const { return magnifierWidget_; }
    void refreshMagnifier();

    // ---- 单幅/整幅影像图层（REQ-RAS-01）----------------------------------
    /** 添加已配准影像图层（来源投影 sourceProjection，范围 extent），返回图层 id。 */
    QString addImageLayer(const QImage& image, const Extent& extent,
                          const QString& sourceProjection = QStringLiteral("EPSG:3857"),
                          double opacity = 1.0, const QString& layerId = QString());
    /** 从文件加载整幅影像并添加到地图。 */
    QString addImageFileLayer(const QString& path, const Extent& extent,
                              const QString& sourceProjection = QStringLiteral("EPSG:3857"),
                              double opacity = 1.0, const QString& layerId = QString());
    /** 添加 WMS 瓦片图层（REQ-SRC-02；参数同 TileWMSSource，例如 LAYERS/STYLES/VERSION/TIME）。 */
    QString addWmsLayer(const QString& url, const QVariantMap& params, double opacity = 1.0,
                        const QString& layerId = QString());

    // ---- Overlay 浮层宿主（REQ-UI-03）------------------------------------
    /** 将 QWidget 作为地图 Overlay 挂载到地理坐标（MapWidget 接管所有权）。 */
    bool addOverlayWidget(const QString& id, QWidget* widget, const Coordinate& position,
                          maplite::OverlayPositioning positioning =
                              maplite::OverlayPositioning::TopLeft,
                          const QPointF& offset = QPointF(0.0, 0.0));
    bool setOverlayPosition(const QString& id, const Coordinate& position);
    bool setOverlayOffset(const QString& id, const QPointF& offset);
    bool setOverlayPositioning(const QString& id, maplite::OverlayPositioning positioning);
    bool removeOverlayWidget(const QString& id);
    void hideOverlay(const QString& id);
    QWidget* overlayWidget(const QString& id) const;
    QStringList overlayWidgetIds() const;
    /** 便捷弹窗：挂载内容控件并自动关闭旧同名弹窗。 */
    QWidget* showOverlayPopup(const QString& id, QWidget* content, const Coordinate& position,
                              maplite::OverlayPositioning positioning =
                                  maplite::OverlayPositioning::BottomCenter,
                              const QPointF& offset = QPointF(0.0, -12.0));
    /** 便捷悬停气泡提示（超时自动隐藏）。 */
    QWidget* showOverlayTooltip(const QString& id, const QString& text,
                                const Coordinate& position, int timeoutMs = 3000);

    // ---- 导出（REQ-EXP-01）-----------------------------------------------
    /** 离屏渲染当前地图为图片（含底图、矢量、地形/模型[GL 可用时]；可选控件）。 */
    QImage renderToImage(const QSize& logicalSize = QSize(), double pixelRatio = 1.0,
                         bool includeControls = false);
    bool exportImage(const QString& path, const QSize& logicalSize = QSize(),
                     double pixelRatio = 1.0, bool includeControls = false);
    /** 将当前地图导出为 PDF 文件（按页面尺寸与 150 DPI 渲染后写入）。 */
    bool exportPdf(const QString& path, const QSizeF& pageSizeMm = QSizeF(210.0, 297.0));
    /** 按地图比例尺与 DPI 出图；extent 为空时使用当前视图范围。 */
    bool exportImageAtScale(const QString& path, double scaleDenominator, double dpi,
                            const Extent& extent = Extent::empty(),
                            bool includeControls = false);
    /** 地面分辨率（米/像素） = 比例尺分母 × 0.0254 / DPI。 */
    static double groundResolutionForScale(double scaleDenominator, double dpi);

    // ---- 状态持久化、链接与视角书签（REQ-EXP-02）-------------------------
    QJsonObject saveState() const;
    bool restoreState(const QJsonObject& state, QString* error = nullptr);
    QString stateToUrlQuery() const;
    bool restoreFromUrlQuery(const QString& query, QString* error = nullptr);
    bool addBookmark(const QString& name);
    bool removeBookmark(const QString& name);
    QStringList bookmarks() const;
    bool gotoBookmark(const QString& name);
    bool saveBookmarks(const QString& path) const;
    bool loadBookmarks(const QString& path, QString* error = nullptr);

    // ---- 控件宿主（REQ-UI-01）--------------------------------------------
    /** 添加任意 QWidget 控件到指定角落（MapWidget 接管所有权，移除时删除）。 */
    bool addControlWidget(QWidget* widget,
                          maplite::ControlPosition position = maplite::ControlPosition::TopLeft,
                          const QString& id = QString());
    bool removeControlWidget(QWidget* widget);
    QWidget* controlWidget(const QString& id) const;
    QVector<QWidget*> controlWidgets() const;
    int controlMargin() const;
    void setControlMargin(int px);
    /** 添加/移除内置比例尺控件（BottomLeft）。 */
    ScaleLineWidget* addScaleLineControl(
        maplite::ControlPosition position = maplite::ControlPosition::BottomLeft);
    void removeScaleLineControl();
    ScaleLineWidget* scaleLineWidget() const { return scaleLineWidget_; }
    /** 添加缩放滑块控件并自动与 View 缩放联动。 */
    ZoomSliderWidget* addZoomSliderControl(
        maplite::ControlPosition position = maplite::ControlPosition::BottomRight,
        Qt::Orientation orientation = Qt::Horizontal, bool showButtons = true);
    void removeZoomSliderControl();
    ZoomSliderWidget* zoomSliderWidget() const { return zoomSliderWidget_; }
    // ---- 内置控件（REQ-UI-02）--------------------------------------------
    RotateControlWidget* addRotateControl(
        maplite::ControlPosition position = maplite::ControlPosition::TopRight);
    MousePositionWidget* addMousePositionControl(
        maplite::ControlPosition position = maplite::ControlPosition::BottomLeft);
    AttributionWidget* addAttributionControl(
        maplite::ControlPosition position = maplite::ControlPosition::BottomRight);
    LegendWidget* addLegendControl(
        maplite::ControlPosition position = maplite::ControlPosition::TopLeft);
    OverviewMapWidget* addOverviewMapControl(
        maplite::ControlPosition position = maplite::ControlPosition::TopLeft);
    QWidget* addFullscreenControl(
        maplite::ControlPosition position = maplite::ControlPosition::TopRight);
    void toggleFullScreen();
    bool isMapFullScreen() const;
    /** 更新定位标记（REQ-UI-02/INT-04 无 Qt Positioning 依赖的注入接口）。 */
    void updateGeolocation(double lonDeg, double latDeg, double accuracyMeters = 0.0,
                           double headingDeg = 0.0, bool visible = true);
    /** 设备朝向（度）驱动地图旋转（REQ-INT-04，可注入传感器读数）。 */
    void setDeviceOrientation(double headingDeg);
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
    // ---- 导航交互配置（REQ-INT-03）--------------------------------------
    bool dragPanEnabled() const { return dragPanEnabled_; }
    void setDragPanEnabled(bool enabled) { dragPanEnabled_ = enabled; }
    bool dragRotateEnabled() const { return dragRotateEnabled_; }
    void setDragRotateEnabled(bool enabled) { dragRotateEnabled_ = enabled; }
    bool wheelZoomEnabled() const { return wheelZoomEnabled_; }
    void setWheelZoomEnabled(bool enabled) { wheelZoomEnabled_ = enabled; }
    bool doubleClickZoomEnabled() const { return doubleClickZoomEnabled_; }
    void setDoubleClickZoomEnabled(bool enabled) { doubleClickZoomEnabled_ = enabled; }
    bool keyboardPanZoomEnabled() const { return keyboardPanZoomEnabled_; }
    void setKeyboardPanZoomEnabled(bool enabled) { keyboardPanZoomEnabled_ = enabled; }
    /** 以指定像素为锚点缩放（保持该像素下地理坐标不动）。 */
    void zoomAroundPixel(const QPointF& pixel, double zoom);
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
    /** 清除当前地形数据源（本地/在线）并恢复无地形状态。 */
    void clearTerrain();
    bool loadModelFile(const QString& path, double lon, double lat);
    /** 按模型实例 id 移除已加载的模型并释放渲染资源；返回是否找到。 */
    bool removeModel(const QString& id);
    bool loadGeoJsonFile(const QString& path);
    bool load3DTiles(const QString& urlOrLocalPath,
                     double anchorLon = qQNaN(), double anchorLat = qQNaN(),
                     const QHash<QString, QString>& headers = QHash<QString, QString>());
    void clear3DTiles();
    source::Tile3DSource* tile3DSource() const;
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
    void tiles3DLoaded(const QString& sourceUrl, int tileCount);
    void tiles3DLoadFailed(const QString& error);
    void tiles3DClicked(const QString& layerId, const QString& tileId,
                        double lon, double lat, double elevation);
    void flyFinished();
    /** 一帧渲染提交完成后触发（REQ-VIEW-05）。 */
    void renderComplete();
    /** 拖放文件加载结果（REQ-INT-04）。 */
    void fileDropped(const QString& path);
    void fileDropFailed(const QString& path, const QString& error);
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
    void resizeEvent(QResizeEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void syncCamera();
    void syncRendererSources();
    void updateOverlayWidgets();
    void watchTileSource(source::TileSource* source);
    QString tileLayerIdForSource(const source::TileSource* source) const;
    void enqueueTileTexture(source::TileSource* source, const TileCoord& coord,
                            const QImage& image);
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
    // 帧调度
    void scheduleFrame();
    void onFrameTimer();
    void updateFrameInterval();
    double currentRefreshRate() const;
    // 交互/动画运动降级
    void markMotion();
    void onMotionSettled();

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
    QVector<source::Tile3DSource*> retiredTile3DSources_;
    int tile3DLayerCounter_ = 0;
    bool onlineTerrainEnabled_ = false;
    QTimer terrainRepaintTimer_;
    double verticalExaggeration_ = 1.5;
    DisplayScaleMode displayScaleMode_ = DisplayScaleMode::Auto;
    qreal lastEffectivePixelRatio_ = -1.0;
    bool glReady_ = false;
    bool tileTexturesDirty_ = false;
    struct PendingTile {
        QString layerId;
        QString key;
        TileCoord coord;
        QImage image;
        quint64 order = 0;
    };
    QHash<QString, PendingTile> pendingTileTextures_;
    quint64 pendingTileSeq_ = 0;
    QSet<const source::TileSource*> watchedTileSources_;
    ControlHost* controlHost_ = nullptr;
    ScaleLineWidget* scaleLineWidget_ = nullptr;
    ZoomSliderWidget* zoomSliderWidget_ = nullptr;
    QHash<QString, QJsonObject> bookmarks_;
    QHash<QString, QWidget*> overlayWidgets_;
    QHash<QString, CustomLayerRenderer> customLayerRenderers_;
    bool gridDebugEnabled_ = false;
    bool magnifierEnabled_ = false;
    QWidget* magnifierWidget_ = nullptr;
    QTimer* magnifierTimer_ = nullptr;
    QPointF magnifierCenter_{0.0, 0.0};
    double magnifierRadius_ = 90.0;
    double magnifierZoom_ = 2.5;
    QCache<QString, QImage> labelImageCache_;
    int labelCacheFontPixels_ = 0;
    qreal labelCacheDpr_ = 0.0;
    QPointF lastMouse_;
    bool dragging_ = false;
    bool rotating_ = false;
    bool inertiaEnabled_ = true;
    bool dragPanEnabled_ = true;
    bool dragRotateEnabled_ = true;
    bool wheelZoomEnabled_ = true;
    bool doubleClickZoomEnabled_ = true;
    bool keyboardPanZoomEnabled_ = true;
    bool inertiaActive_ = false;
    double cameraElevation_ = 0.0; // 倾斜 2D 相机离地高度；拖拽/惯性期间冻结，空闲时平滑逼近
    double dragGroundZ_ = 0.0;     // 本次拖拽锁定的地面拾取高度，避免拖动中平面抖动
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
    // 统一帧调度：脏请求合并且对齐显示刷新周期，避免事件洪峰驱动突发重绘。
    QTimer frameTimer_;
    QElapsedTimer frameCadenceClock_;
    qint64 frameIntervalNs_ = 16666667;
    qint64 lastFrameStartNs_ = -1;
    bool framePending_ = false;
    bool frameScheduled_ = false;
    bool painting_ = false;
    // 交互/动画降级状态：停止交互后延迟 kMotionSettleMs 再恢复完整质量。
    static constexpr int kMotionSettleMs = 150;
    bool motionActive_ = false;
    QTimer motionSettleTimer_;
    QOpenGLFunctions_3_3_Core* gl_ = nullptr;
};

} // namespace qt
} // namespace maplite
