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
};

} // namespace maplite
