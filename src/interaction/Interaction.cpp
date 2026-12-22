#include "maplite/interaction/Interaction.h"
#include "maplite/core/Map.h"
#include "maplite/source/VectorSource.h"

#include <QUuid>
#include <cmath>

namespace maplite {

namespace {

style::Style defaultSketchStyle()
{
    style::Style s;
    s.fill = style::Fill{QColor(45, 140, 255, 70)};
    style::Stroke stroke;
    stroke.color = QColor(20, 110, 230, 235);
    stroke.width = 2.0f;
    stroke.lineDash = {6.0f, 4.0f};
    s.stroke = stroke;
    style::CircleStyle handle;
    handle.radius = 4.5f;
    handle.fill = style::Fill{QColor(255, 255, 255, 240)};
    handle.stroke = style::Stroke{QColor(20, 110, 230, 255), 2.0f};
    s.circle = handle;
    return s;
}

} // namespace

Interaction::Interaction(QObject* parent)
    : QObject(parent)
{
}

void Interaction::setActive(bool active)
{
    if (active_ == active) {
        return;
    }
    active_ = active;
    emit activeChanged(active_);
}

Map* Interaction::map() const
{
    return map_.data();
}

void Interaction::setMap(Map* map)
{
    map_ = map;
}

bool Interaction::handlePointerDown(const QPointF&, Qt::MouseButton, Qt::KeyboardModifiers)
{
    return false;
}

bool Interaction::handlePointerMove(const QPointF&, Qt::KeyboardModifiers)
{
    return false;
}

bool Interaction::handlePointerUp(const QPointF&, Qt::MouseButton, Qt::KeyboardModifiers)
{
    return false;
}

bool Interaction::handleDoubleClick(const QPointF&, Qt::MouseButton, Qt::KeyboardModifiers)
{
    return false;
}

bool Interaction::handleKey(int, Qt::KeyboardModifiers)
{
    return false;
}

SelectInteraction::SelectInteraction(QObject* parent)
    : Interaction(parent)
{
}

void SelectInteraction::clearSelection()
{
    if (selected_.isEmpty()) {
        return;
    }
    selected_.clear();
    emit selectionChanged();
}

bool SelectInteraction::handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                          Qt::KeyboardModifiers)
{
    if (!active_ || !map_ || button != Qt::LeftButton) {
        return false;
    }
    downPixel_ = pixel;
    pointerDown_ = true;
    // 不消费按下事件，以便地图仍可拖拽平移。
    return false;
}

bool SelectInteraction::handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                                        Qt::KeyboardModifiers)
{
    if (!active_ || !map_ || button != Qt::LeftButton) {
        return false;
    }
    const bool hadDown = pointerDown_;
    pointerDown_ = false;
    // 若记录过按下位置，则仅在位移不超过点击阈值时视为单击选择。
    if (hadDown) {
        const double dx = pixel.x() - downPixel_.x();
        const double dy = pixel.y() - downPixel_.y();
        if (std::hypot(dx, dy) > kClickMoveThresholdPx) {
            return false;
        }
    }
    selected_ = map_->getFeaturesAtPixel(pixel, tolerancePx_);
    emit selectionChanged();
    return true;
}

DrawInteraction::DrawInteraction(source::VectorSource* target, DrawType type, QObject* parent)
    : Interaction(parent)
    , target_(target)
    , type_(type)
    , sketchStyle_(defaultSketchStyle())
{
}

source::VectorSource* DrawInteraction::target() const
{
    return target_.data();
}

void DrawInteraction::setTarget(source::VectorSource* target)
{
    target_ = target;
}

void DrawInteraction::startIfNeeded()
{
    if (drawing_) {
        return;
    }
    drawing_ = true;
    vertices_.clear();
    sketch_.reset();
    emit drawStart();
    emit sketchChanged();
}

void DrawInteraction::addVertex(const Coordinate& c)
{
    if (!vertices_.isEmpty() && vertices_.last().approximatelyEqual(c, 1e-9)) {
        return;
    }
    vertices_.push_back(c);
    emit sketchChanged();
}

std::shared_ptr<geom::Geometry> DrawInteraction::buildGeometry(bool closed) const
{
    switch (type_) {
    case DrawType::Point:
        if (vertices_.isEmpty()) {
            return nullptr;
        }
        return std::make_shared<geom::Point>(vertices_.first());
    case DrawType::LineString:
        if (vertices_.size() < 2) {
            return nullptr;
        }
        return std::make_shared<geom::LineString>(vertices_);
    case DrawType::Polygon: {
        if (vertices_.size() < 3) {
            return nullptr;
        }
        QVector<Coordinate> ring = vertices_;
        if (closed && !ring.first().approximatelyEqual(ring.last(), 1e-12)) {
            ring.push_back(ring.first());
        }
        auto poly = std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring});
        poly->closeRings();
        return poly;
    }
    case DrawType::Circle: {
        if (vertices_.isEmpty()) {
            return nullptr;
        }
        const Coordinate center = vertices_.first();
        const double radius = (vertices_.size() >= 2) ? center.distance2D(vertices_.last())
                                                      : center.distance2D(cursor_);
        if (!(radius > 0.0)) {
            return nullptr;
        }
        return std::make_shared<geom::Circle>(center, radius);
    }
    }
    return nullptr;
}

void DrawInteraction::updateSketch(const Coordinate& cursor)
{
    cursor_ = cursor;
    switch (type_) {
    case DrawType::Point:
        sketch_ = vertices_.isEmpty() ? std::make_shared<geom::Point>(cursor)
                                      : std::make_shared<geom::Point>(vertices_.first());
        break;
    case DrawType::LineString: {
        QVector<Coordinate> coords = vertices_;
        coords.push_back(cursor);
        sketch_ = std::make_shared<geom::LineString>(coords);
        break;
    }
    case DrawType::Polygon: {
        QVector<Coordinate> ring = vertices_;
        ring.push_back(cursor);
        if (ring.size() >= 3 && !ring.first().approximatelyEqual(ring.last(), 1e-12)) {
            ring.push_back(ring.first());
        }
        sketch_ = std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring});
        break;
    }
    case DrawType::Circle: {
        if (vertices_.isEmpty()) {
            sketch_ = std::make_shared<geom::Circle>(cursor, 0.0);
        } else {
            sketch_ = std::make_shared<geom::Circle>(vertices_.first(),
                                                     vertices_.first().distance2D(cursor));
        }
        break;
    }
    }
    emit sketchChanged();
}

bool DrawInteraction::canFinish() const
{
    switch (type_) {
    case DrawType::Point:
        return !vertices_.isEmpty();
    case DrawType::LineString:
        return vertices_.size() >= 2;
    case DrawType::Polygon:
        return vertices_.size() >= 3;
    case DrawType::Circle:
        return vertices_.size() >= 1 && vertices_.first().distance2D(cursor_) > 0.0;
    }
    return false;
}

bool DrawInteraction::finishDrawing()
{
    if (!drawing_ || !canFinish()) {
        return false;
    }
    auto geom = buildGeometry(true);
    if (!geom) {
        return false;
    }
    auto feature = std::make_shared<Feature>(QUuid::createUuid().toString(QUuid::WithoutBraces), geom);
    if (featureStyles_) {
        feature->setStyles(*featureStyles_);
    }
    if (target_) {
        target_->addFeature(feature);
    }
    drawing_ = false;
    vertices_.clear();
    sketch_.reset();
    emit sketchChanged();
    emit drawEnd(feature);
    return true;
}

void DrawInteraction::abortDrawing()
{
    if (!drawing_) {
        return;
    }
    drawing_ = false;
    vertices_.clear();
    sketch_.reset();
    emit sketchChanged();
    emit drawAbort();
}

bool DrawInteraction::handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                        Qt::KeyboardModifiers)
{
    if (!active_ || !map_ || button != Qt::LeftButton) {
        return false;
    }
    downPixel_ = pixel;
    return true;
}

bool DrawInteraction::handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers)
{
    if (!active_ || !map_) {
        return false;
    }
    if (!drawing_ && type_ != DrawType::Circle && type_ != DrawType::Point) {
        return false;
    }
    const Coordinate c = map_->getCoordinateFromPixel(pixel);
    if (type_ == DrawType::Point && !drawing_) {
        // 点绘制模式：悬停时显示待落点预览。
        updateSketch(c);
        return false;
    }
    if (drawing_ || type_ == DrawType::Circle) {
        updateSketch(c);
        return drawing_;
    }
    return false;
}

bool DrawInteraction::handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                                      Qt::KeyboardModifiers)
{
    if (!active_ || !map_ || button != Qt::LeftButton) {
        return false;
    }
    // 双击完成后 Qt 仍会再发一次 release，必须吞掉以免重新开绘或重复落点。
    if (ignoreNextPointerUp_) {
        ignoreNextPointerUp_ = false;
        return true;
    }
    const double dx = pixel.x() - downPixel_.x();
    const double dy = pixel.y() - downPixel_.y();
    if (std::hypot(dx, dy) > 4.0 && type_ != DrawType::Circle) {
        return true;
    }

    const Coordinate c = map_->getCoordinateFromPixel(pixel);
    cursor_ = c;

    if (type_ == DrawType::Point) {
        startIfNeeded();
        vertices_ = {c};
        finishDrawing();
        return true;
    }

    if (type_ == DrawType::Circle) {
        if (!drawing_) {
            startIfNeeded();
            vertices_ = {map_->getCoordinateFromPixel(downPixel_)};
            updateSketch(c);
            return true;
        }
        addVertex(c);
        finishDrawing();
        return true;
    }

    startIfNeeded();
    addVertex(c);
    updateSketch(c);
    return true;
}

bool DrawInteraction::handleDoubleClick(const QPointF& pixel, Qt::MouseButton button,
                                        Qt::KeyboardModifiers)
{
    if (!active_ || !map_ || button != Qt::LeftButton) {
        return false;
    }
    ignoreNextPointerUp_ = true;
    if (type_ == DrawType::Point || type_ == DrawType::Circle) {
        return true;
    }
    const Coordinate c = map_->getCoordinateFromPixel(pixel);
    startIfNeeded();
    addVertex(c);
    cursor_ = c;
    return finishDrawing();
}

bool DrawInteraction::handleKey(int key, Qt::KeyboardModifiers)
{
    if (!active_) {
        return false;
    }
    if (key == Qt::Key_Escape) {
        if (drawing_) {
            abortDrawing();
            return true;
        }
        return false;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        if (drawing_) {
            return finishDrawing();
        }
    }
    return false;
}

} // namespace maplite
