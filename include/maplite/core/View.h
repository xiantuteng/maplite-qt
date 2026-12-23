#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/core/Extent.h"
#include "maplite/core/Projection.h"
#include "maplite/core/Types.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QTimer>
#include <QVector>
#include <functional>
#include <optional>

namespace maplite {

class View : public QObject {
    Q_OBJECT
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(double rotation READ rotation WRITE setRotation NOTIFY rotationChanged)
    Q_PROPERTY(double pitch READ pitch WRITE setPitch NOTIFY pitchChanged)
    Q_PROPERTY(maplite::ViewMode mode READ mode WRITE setMode NOTIFY modeChanged)
public:
    explicit View(QObject* parent = nullptr);

    Coordinate center() const { return center_; }
    void setCenter(const Coordinate& center);

    double zoom() const { return zoom_; }
    void setZoom(double zoom);

    double resolution() const;
    void setResolution(double resolution);

    double rotation() const { return rotation_; }
    void setRotation(double rotationRad);

    double pitch() const { return pitch_; }
    void setPitch(double pitchDeg);

    ViewMode mode() const { return mode_; }
    void setMode(ViewMode mode);

    QString projectionCode() const { return projectionCode_; }
    void setProjection(const QString& code);

    void fitExtent(const Extent& extent, int widthPx, int heightPx, double paddingPx = 0.0);

    /** Visible map extent for a viewport of the given pixel size. */
    Extent calculateExtent(int widthPx, int heightPx) const;

    // ---- 视图内边距（REQ-VIEW-02）----------------------------------------
    /** 设置四向内边距（逻辑像素），保留给工具条/控件/浮层；地图中心对齐内容区域中心。 */
    void setPadding(double top, double right, double bottom, double left);
    void setPadding(double all);
    void clearPadding();
    double paddingTop() const { return paddingTop_; }
    double paddingRight() const { return paddingRight_; }
    double paddingBottom() const { return paddingBottom_; }
    double paddingLeft() const { return paddingLeft_; }
    bool hasPadding() const;
    /** 内容区域中心在视口中的像素位置（满视口中心 + 内边距偏移）。 */
    QPointF contentCenter(int widthPx, int heightPx) const;

    // ---- 视图动画（REQ-VIEW-01）------------------------------------------
    struct AnimationOptions {
        std::optional<Coordinate> center;
        std::optional<double> zoom;
        std::optional<double> rotationRad;
        std::optional<double> pitchDeg;
        int durationMs = 300;
        /** 缓动函数：输入 [0,1] 输出 [0,1]；为空时使用 smoothstep。 */
        std::function<double(double)> easing;
    };
    /** 平滑动画到目标状态；再次调用会取消当前动画并开始新动画。 */
    void animateTo(const AnimationOptions& options);
    /** 分段/路径动画：依次执行多个目标状态段。 */
    void animateSequence(const QVector<AnimationOptions>& segments);
    void cancelAnimation();
    bool isAnimating() const { return animationActive_; }
    double animationProgress() const { return animationProgress_; }
    /** 以当前动画段起点为 0 推进到 nowMs（供测试/外部时钟驱动；自动定时器也调用此函数）。 */
    void stepAnimation(qint64 nowMs);

    // ---- 视图移动生命周期（REQ-VIEW-05）----------------------------------
    bool isMoving() const { return moving_; }

    double minZoom() const { return minZoom_; }
    void setMinZoom(double zoom);
    double maxZoom() const { return maxZoom_; }
    void setMaxZoom(double zoom);

    Extent constrainExtent() const { return constrainExtent_; }
    bool hasConstrainExtent() const { return constrainExtent_.isValid(); }
    void setConstrainExtent(const Extent& extent);
    void clearConstrainExtent();

    bool constrainResolution() const { return constrainResolution_; }
    void setConstrainResolution(bool constrain);

    static constexpr double kMinZoom = 0.0;
    static constexpr double kMaxZoom = 22.0;
    static constexpr double kMaxPitch3D = 75.0;

signals:
    void viewChanged();
    void centerChanged();
    void zoomChanged(double zoom);
    void rotationChanged(double rotation);
    void pitchChanged(double pitch);
    void modeChanged(maplite::ViewMode mode);
    void projectionChanged(const QString& code);
    void moveStarted();
    void moveEnded();
    void animationStarted();
    void animationStep(double progress);
    void animationFinished();
    void animationCanceled();

private:
    void emitViewChanged();
    void notifyMoving();
    void emitMoveEndedNow();
    void startNextAnimationSegment();
    void stopAnimationTimer();
    double clampZoom(double z) const;
    double clampPitch(double p) const;
    Coordinate applyCenterConstraints(const Coordinate& center) const;
    double applyResolutionConstraint(double zoom) const;

    Coordinate center_{0.0, 0.0};
    double zoom_ = 2.0;
    double rotation_ = 0.0;
    double pitch_ = 0.0;
    ViewMode mode_ = ViewMode::Mode2D;
    QString projectionCode_ = QStringLiteral("EPSG:3857");
    double minZoom_ = kMinZoom;
    double maxZoom_ = kMaxZoom;
    Extent constrainExtent_ = Extent::empty();
    bool constrainResolution_ = false;

    double paddingTop_ = 0.0;
    double paddingRight_ = 0.0;
    double paddingBottom_ = 0.0;
    double paddingLeft_ = 0.0;

    bool applyingAnimation_ = false;
    bool animationActive_ = false;
    QVector<AnimationOptions> animationSegments_;
    int animationSegmentIndex_ = 0;
    Coordinate animStartCenter_;
    double animStartZoom_ = 0.0;
    double animStartRotation_ = 0.0;
    double animStartPitch_ = 0.0;
    double animTargetZoom_ = 0.0;
    double animTargetRotation_ = 0.0;
    double animTargetPitch_ = 0.0;
    Coordinate animTargetCenter_;
    double animationProgress_ = 0.0;
    QElapsedTimer animationClock_;
    QTimer animationTimer_;

    bool moving_ = false;
    QTimer moveEndTimer_;
};

} // namespace maplite
