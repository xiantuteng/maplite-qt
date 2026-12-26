#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QVector>
#include <algorithm>
#include <memory>
#include <optional>

namespace maplite {

class Map;

namespace source {
class VectorSource;
}

/**
 * 可插拔地图交互基类（对标 OpenLayers Interaction）。
 * 指针处理函数在事件被消费时返回 true。
 */
class Interaction : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
public:
    explicit Interaction(QObject* parent = nullptr);
    ~Interaction() override = default;

    /** 当前是否启用该交互。 */
    bool active() const { return active_; }
    /** 启用或禁用该交互，状态变化时触发 activeChanged 信号。 */
    void setActive(bool active);

    /** 获取当前绑定的地图对象（对象销毁后返回 nullptr）。 */
    Map* map() const;
    /** 绑定或解绑地图对象；实现位于 .cpp 以保持头文件可独立编译。 */
    virtual void setMap(Map* map);

    /** 处理指针按下事件；消费事件时返回 true。 */
    virtual bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                   Qt::KeyboardModifiers modifiers);
    /** 处理指针移动事件；消费事件时返回 true。 */
    virtual bool handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers);
    /** 处理指针抬起事件；消费事件时返回 true。 */
    virtual bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                                 Qt::KeyboardModifiers modifiers);
    /** 处理双击事件；消费事件时返回 true。 */
    virtual bool handleDoubleClick(const QPointF& pixel, Qt::MouseButton button,
                                   Qt::KeyboardModifiers modifiers);
    /** 处理键盘事件（如 Escape 取消绘制）；消费事件时返回 true。 */
    virtual bool handleKey(int key, Qt::KeyboardModifiers modifiers);

signals:
    void activeChanged(bool active);

protected:
    bool active_ = true;
    QPointer<Map> map_;
};

class SelectInteraction : public Interaction {
    Q_OBJECT
public:
    explicit SelectInteraction(QObject* parent = nullptr);

    double tolerancePx() const { return tolerancePx_; }
    void setTolerancePx(double px) { tolerancePx_ = std::max(0.0, px); }

    QVector<std::shared_ptr<Feature>> selectedFeatures() const { return selected_; }
    void clearSelection();

    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                         Qt::KeyboardModifiers modifiers) override;

signals:
    void selectionChanged();

private:
    double tolerancePx_ = 6.0;
    QVector<std::shared_ptr<Feature>> selected_;
    QPointF downPixel_;
    bool pointerDown_ = false;
    static constexpr double kClickMoveThresholdPx = 5.0;
};

enum class DrawType {
    Point = 0,
    LineString,
    Polygon,
    Circle
};

class DrawInteraction : public Interaction {
    Q_OBJECT
public:
    explicit DrawInteraction(source::VectorSource* target, DrawType type, QObject* parent = nullptr);

    /** 获取当前绘制几何类型。 */
    DrawType drawType() const { return type_; }
    /** 获取绘制完成时写入的目标矢量数据源（对象销毁后返回 nullptr）。 */
    source::VectorSource* target() const;
    /** 设置绘制完成时写入的目标矢量数据源；实现位于 .cpp 以保持头文件可独立编译。 */
    void setTarget(source::VectorSource* target);

    bool drawing() const { return drawing_; }
    std::shared_ptr<geom::Geometry> sketch() const { return sketch_; }
    /** 已提交的顶点（不含跟随光标的橡皮筋端点）。 */
    const QVector<Coordinate>& vertices() const { return vertices_; }
    /** 最近一次光标/鼠标映射到的地图坐标。 */
    Coordinate cursor() const { return cursor_; }

    /** 绘制草图（橡皮筋）样式：线描边、面填充及句柄圆点样式。 */
    const style::Style& sketchStyle() const { return sketchStyle_; }
    void setSketchStyle(const style::Style& style) { sketchStyle_ = style; }

    /** 绘制完成时写入新要素的符号样式（可选，覆盖图层默认样式）。 */
    const std::optional<style::StyleList>& featureStyles() const { return featureStyles_; }
    void setFeatureStyle(const style::Style& style) { featureStyles_ = style::StyleList{style}; }
    void setFeatureStyles(const style::StyleList& styles) { featureStyles_ = styles; }
    void clearFeatureStyle() { featureStyles_.reset(); }

    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers) override;
    bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                         Qt::KeyboardModifiers modifiers) override;
    bool handleDoubleClick(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handleKey(int key, Qt::KeyboardModifiers modifiers) override;

    void abortDrawing();
    bool finishDrawing();

signals:
    void drawStart();
    void drawEnd(std::shared_ptr<maplite::Feature> feature);
    void drawAbort();
    /** 草图/顶点/光标变化时触发，便于视图刷新橡皮筋。 */
    void sketchChanged();

private:
    void startIfNeeded();
    void addVertex(const Coordinate& c);
    void updateSketch(const Coordinate& cursor);
    std::shared_ptr<geom::Geometry> buildGeometry(bool closed) const;
    bool canFinish() const;

    QPointer<source::VectorSource> target_;
    DrawType type_ = DrawType::Point;
    bool drawing_ = false;
    bool ignoreNextPointerUp_ = false;
    QVector<Coordinate> vertices_;
    Coordinate cursor_;
    QPointF downPixel_;
    std::shared_ptr<geom::Geometry> sketch_;
    style::Style sketchStyle_;
    std::optional<style::StyleList> featureStyles_;
};

/** 悬停交互（REQ-INT-01）：跟踪指针下要素变化并发出进入/离开信号（节流由调用方控制频率）。 */
class HoverInteraction : public Interaction {
    Q_OBJECT
public:
    explicit HoverInteraction(QObject* parent = nullptr);
    double tolerancePx() const { return tolerancePx_; }
    void setTolerancePx(double px) { tolerancePx_ = std::max(0.0, px); }
    QVector<std::shared_ptr<Feature>> hoveredFeatures() const { return hovered_; }
    void clearHover();
    bool handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers) override;
    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
signals:
    void hoverChanged();
    void featureHovered(const QString& featureId);
    void featureUnhovered(const QString& featureId);

private:
    double tolerancePx_ = 6.0;
    QVector<std::shared_ptr<Feature>> hovered_;
};

/** 框选交互（REQ-INT-01）：左键拖拽矩形选择要素；Ctrl 切换、Shift 追加。 */
class BoxSelectInteraction : public Interaction {
    Q_OBJECT
public:
    explicit BoxSelectInteraction(QObject* parent = nullptr);
    QVector<std::shared_ptr<Feature>> selectedFeatures() const { return selected_; }
    void setSelectedFeatures(const QVector<std::shared_ptr<Feature>>& features);
    void clearSelection();
    bool isDragging() const { return dragging_; }
    bool hasBox() const { return dragging_ || boxVisible_; }
    QRectF boxRect() const; // 像素矩形
    const style::Style& boxStyle() const { return boxStyle_; }
    void setBoxStyle(const style::Style& style) { boxStyle_ = style; }
    double minDragPx() const { return minDragPx_; }
    void setMinDragPx(double px) { minDragPx_ = std::max(0.0, px); }

    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers) override;
    bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                         Qt::KeyboardModifiers modifiers) override;

signals:
    void selectionChanged();
    void boxChanged();

private:
    double tolerancePx_ = 0.0;
    double minDragPx_ = 3.0;
    bool dragging_ = false;
    bool boxVisible_ = false;
    QPointF startPixel_;
    QPointF currentPixel_;
    QVector<std::shared_ptr<Feature>> selected_;
    style::Style boxStyle_;
};

/** 顶点修改交互（REQ-INT-02 基础版）：拖拽点/线/面顶点，支持像素容差与吸附到另一要素源。 */
class ModifyInteraction : public Interaction {
    Q_OBJECT
public:
    explicit ModifyInteraction(source::VectorSource* target = nullptr, QObject* parent = nullptr);
    void setSource(source::VectorSource* source);
    source::VectorSource* source() const;
    void setTolerancePx(double px) { tolerancePx_ = std::max(0.0, px); }
    double tolerancePx() const { return tolerancePx_; }
    void setSnapSource(source::VectorSource* source) { snapSource_ = source; }
    source::VectorSource* snapSource() const { return snapSource_.data(); }
    void setSnapTolerancePx(double px) { snapTolerancePx_ = std::max(0.0, px); }
    double snapTolerancePx() const { return snapTolerancePx_; }
    bool isDragging() const { return dragging_; }
    QString activeFeatureId() const { return activeId_; }
    int activeRingIndex() const { return activeRing_; }
    int activePointIndex() const { return activePoint_; }

    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers) override;
    bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                         Qt::KeyboardModifiers modifiers) override;

signals:
    void modifyStart(const QString& featureId);
    void modifyChanged(const QString& featureId);
    void modifyEnd(const QString& featureId);

private:
    bool findVertex(const QPointF& pixel, QString* featureId, int* ringIndex, int* pointIndex) const;
    bool insertVertexAtMidpoint(const QPointF& pixel, QString* featureId, int* ringIndex,
                                int* pointIndex);
    bool deleteVertex(const QString& featureId, int ringIndex, int pointIndex);
    QPointer<source::VectorSource> target_;
    QPointer<source::VectorSource> snapSource_;
    double tolerancePx_ = 6.0;
    double snapTolerancePx_ = 8.0;
    bool dragging_ = false;
    QString activeId_;
    int activeRing_ = -1;
    int activePoint_ = -1;
};

/** 要素平移交互（REQ-INT-02 基础版）：拖动要素整体平移。 */
class TranslateInteraction : public Interaction {
    Q_OBJECT
public:
    explicit TranslateInteraction(source::VectorSource* target = nullptr, QObject* parent = nullptr);
    void setSource(source::VectorSource* source);
    source::VectorSource* source() const;
    void setTolerancePx(double px) { tolerancePx_ = std::max(0.0, px); }
    double tolerancePx() const { return tolerancePx_; }
    bool isDragging() const { return dragging_; }
    QString activeFeatureId() const { return activeId_; }

    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers) override;
    bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                         Qt::KeyboardModifiers modifiers) override;

signals:
    void translateStart(const QString& featureId);
    void translateChanged(const QString& featureId);
    void translateEnd(const QString& featureId);

private:
    QPointer<source::VectorSource> target_;
    double tolerancePx_ = 6.0;
    bool dragging_ = false;
    QString activeId_;
    Coordinate startGround_;
    std::shared_ptr<geom::Geometry> originalGeometry_;
};

enum class MeasureMode {
    Distance = 0,
    Area
};

/**
 * 测量交互（REQ-INT-05）：距离/面积测量，支持平面与大地（球面）计算。
 * 单击加点、移动预览、双击或回车完成、Escape 取消、Backspace 撤销上一点。
 */
class MeasureInteraction : public Interaction {
    Q_OBJECT
public:
    explicit MeasureInteraction(QObject* parent = nullptr);

    MeasureMode mode() const { return mode_; }
    void setMode(MeasureMode mode);
    bool geodesic() const { return geodesic_; }
    void setGeodesic(bool enabled);
    /** 测量完成后写入的要素数据源（可选）。 */
    source::VectorSource* targetSource() const { return target_; }
    void setTargetSource(source::VectorSource* target);

    bool isMeasuring() const { return active_; }
    const QVector<Coordinate>& vertices() const { return vertices_; }
    Coordinate cursor() const { return cursor_; }
    double value() const { return value_; }
    bool hasResult() const { return hasResult_; }
    QString unit() const { return unit_; }
    QString resultText() const { return resultText_; }
    std::shared_ptr<geom::Geometry> sketch() const;

    const style::Style& sketchStyle() const { return sketchStyle_; }
    void setSketchStyle(const style::Style& style) { sketchStyle_ = style; }

    void reset();
    void finish();

    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers modifiers) override;
    bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                         Qt::KeyboardModifiers modifiers) override;
    bool handleDoubleClick(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers modifiers) override;
    bool handleKey(int key, Qt::KeyboardModifiers modifiers) override;

signals:
    void measureStarted();
    void measureChanged();
    void measureFinished(double value, const QString& unit, const QString& text);
    void measureAborted();

private:
    void recompute();
    bool canFinish() const;
    QString projectionCode() const;

    MeasureMode mode_ = MeasureMode::Distance;
    bool geodesic_ = true;
    QPointer<source::VectorSource> target_;
    bool active_ = false;
    QVector<Coordinate> vertices_;
    Coordinate cursor_;
    std::shared_ptr<geom::Geometry> sketch_;
    style::Style sketchStyle_;
    double value_ = 0.0;
    bool hasResult_ = false;
    QString unit_;
    QString resultText_;
};

} // namespace maplite
