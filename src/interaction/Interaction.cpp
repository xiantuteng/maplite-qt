#include "maplite/interaction/Interaction.h"
#include "maplite/core/Map.h"
#include "maplite/core/Sphere.h"
#include "maplite/geom/Geometry.h"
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
                                        Qt::KeyboardModifiers modifiers)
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
    const QVector<std::shared_ptr<Feature>> hits = map_->getFeaturesAtPixel(pixel, tolerancePx_);
    const bool additive = modifiers.testFlag(Qt::ShiftModifier);
    const bool toggle = modifiers.testFlag(Qt::ControlModifier)
        || modifiers.testFlag(Qt::MetaModifier);
    if (additive || toggle) {
        for (const auto& hit : hits) {
            if (!hit) {
                continue;
            }
            const auto existing = std::find_if(selected_.begin(), selected_.end(),
                                               [&](const std::shared_ptr<Feature>& f) {
                                                   return f && f->id() == hit->id();
                                               });
            if (existing != selected_.end()) {
                if (toggle) {
                    selected_.erase(existing);
                }
            } else {
                selected_.append(hit);
            }
        }
    } else {
        selected_ = hits;
    }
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


// ---------------------------------------------------------------------------
// HoverInteraction (REQ-INT-01)
// ---------------------------------------------------------------------------

HoverInteraction::HoverInteraction(QObject* parent)
    : Interaction(parent)
{
}

void HoverInteraction::clearHover()
{
    if (hovered_.isEmpty()) {
        return;
    }
    for (const auto& f : hovered_) {
        if (f) {
            emit featureUnhovered(f->id());
        }
    }
    hovered_.clear();
    emit hoverChanged();
}

bool HoverInteraction::handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers)
{
    if (!active_ || !map_) {
        return false;
    }
    const QVector<std::shared_ptr<Feature>> hits = map_->getFeaturesAtPixel(pixel, tolerancePx_);
    auto sameSet = [](const QVector<std::shared_ptr<Feature>>& a,
                      const QVector<std::shared_ptr<Feature>>& b) {
        if (a.size() != b.size()) {
            return false;
        }
        for (const auto& f : a) {
            if (!f) {
                continue;
            }
            bool found = false;
            for (const auto& g : b) {
                if (g && g->id() == f->id()) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                return false;
            }
        }
        return true;
    };
    if (sameSet(hits, hovered_)) {
        return false;
    }
    for (const auto& f : hovered_) {
        if (!f) {
            continue;
        }
        bool still = false;
        for (const auto& g : hits) {
            if (g && g->id() == f->id()) {
                still = true;
                break;
            }
        }
        if (!still) {
            emit featureUnhovered(f->id());
        }
    }
    for (const auto& g : hits) {
        if (!g) {
            continue;
        }
        bool was = false;
        for (const auto& f : hovered_) {
            if (f && f->id() == g->id()) {
                was = true;
                break;
            }
        }
        if (!was) {
            emit featureHovered(g->id());
        }
    }
    hovered_ = hits;
    emit hoverChanged();
    return !hits.isEmpty();
}

bool HoverInteraction::handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                         Qt::KeyboardModifiers modifiers)
{
    // 不消费按下事件，仅让悬停状态跟随指针。
    handlePointerMove(pixel, modifiers);
    Q_UNUSED(button);
    return false;
}

// ---------------------------------------------------------------------------
// BoxSelectInteraction (REQ-INT-01)
// ---------------------------------------------------------------------------

BoxSelectInteraction::BoxSelectInteraction(QObject* parent)
    : Interaction(parent)
{
    boxStyle_.fill = style::Fill{QColor(33, 150, 243, 50)};
    style::Stroke st;
    st.color = QColor(33, 150, 243, 230);
    st.width = 1.5f;
    st.lineDash = {5.0f, 3.0f};
    boxStyle_.stroke = st;
}

void BoxSelectInteraction::setSelectedFeatures(const QVector<std::shared_ptr<Feature>>& features)
{
    selected_ = features;
    emit selectionChanged();
}

void BoxSelectInteraction::clearSelection()
{
    if (selected_.isEmpty()) {
        return;
    }
    selected_.clear();
    emit selectionChanged();
}

QRectF BoxSelectInteraction::boxRect() const
{
    return QRectF(startPixel_, currentPixel_).normalized();
}

bool BoxSelectInteraction::handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                             Qt::KeyboardModifiers)
{
    if (!active_ || !map_ || button != Qt::LeftButton) {
        return false;
    }
    dragging_ = true;
    boxVisible_ = true;
    startPixel_ = pixel;
    currentPixel_ = pixel;
    emit boxChanged();
    return true;
}

bool BoxSelectInteraction::handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers)
{
    if (!dragging_) {
        return false;
    }
    currentPixel_ = pixel;
    emit boxChanged();
    return true;
}

bool BoxSelectInteraction::handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                                           Qt::KeyboardModifiers modifiers)
{
    if (!dragging_ || button != Qt::LeftButton) {
        return false;
    }
    dragging_ = false;
    currentPixel_ = pixel;
    const QRectF r = boxRect();
    const bool validBox = r.width() >= minDragPx_ || r.height() >= minDragPx_;
    boxVisible_ = false;
    if (validBox && map_) {
        const Coordinate a = map_->getCoordinateFromPixel(r.topLeft());
        const Coordinate b = map_->getCoordinateFromPixel(r.bottomRight());
        if (a.isFinite() && b.isFinite()) {
            Extent e(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x),
                     std::max(a.y, b.y));
            if (e.width() < 1e-9 && e.height() < 1e-9) {
                e.expand(e.center().x + 1e-6, e.center().y + 1e-6);
            }
            const auto hits = map_->getFeaturesInExtent(e);
            const bool additive = modifiers.testFlag(Qt::ShiftModifier);
            const bool toggle = modifiers.testFlag(Qt::ControlModifier)
                || modifiers.testFlag(Qt::MetaModifier);
            if (!additive && !toggle) {
                selected_.clear();
            }
            for (const auto& hit : hits) {
                if (!hit) {
                    continue;
                }
                const auto existing = std::find_if(selected_.begin(), selected_.end(),
                                                   [&](const std::shared_ptr<Feature>& f) {
                                                       return f && f->id() == hit->id();
                                                   });
                if (existing != selected_.end()) {
                    if (toggle) {
                        selected_.erase(existing);
                    }
                } else {
                    selected_.append(hit);
                }
            }
            emit selectionChanged();
        }
    }
    emit boxChanged();
    return true;
}

// ---------------------------------------------------------------------------
// ModifyInteraction / TranslateInteraction (REQ-INT-02 core)
// ---------------------------------------------------------------------------

namespace {

template <typename Fn>
bool forEachVertex(geom::Geometry& g, Fn&& fn)
{
    switch (g.type()) {
    case GeometryType::Point: {
        auto& p = static_cast<geom::Point&>(g);
        if (p.isEmpty()) return false;
        Coordinate c = p.coordinate();
        fn(0, -1, 0, &c);
        p.setCoordinate(c);
        return true;
    }
    case GeometryType::LineString: {
        auto& l = static_cast<geom::LineString&>(g);
        auto coords = l.coordinates();
        for (int i = 0; i < coords.size(); ++i) {
            Coordinate c = coords.at(i);
            fn(0, -1, i, &c);
            coords[i] = c;
        }
        l.setCoordinates(coords);
        return !coords.isEmpty();
    }
    case GeometryType::Polygon: {
        auto& p = static_cast<geom::Polygon&>(g);
        auto rings = p.rings();
        for (int r = 0; r < rings.size(); ++r) {
            for (int i = 0; i < rings[r].size(); ++i) {
                Coordinate c = rings[r][i];
                fn(r, r, i, &c);
                rings[r][i] = c;
            }
        }
        p.setRings(rings);
        return !rings.isEmpty();
    }
    case GeometryType::Circle: {
        auto& c = static_cast<geom::Circle&>(g);
        Coordinate cc = c.center();
        fn(0, -1, 0, &cc);
        c.setCenter(cc);
        return true;
    }
    default:
        return false;
    }
}

void translateGeometry(geom::Geometry& g, double dx, double dy)
{
    auto shift = [&](Coordinate* c) {
        c->x += dx;
        c->y += dy;
    };
    switch (g.type()) {
    case GeometryType::Point: {
        auto& p = static_cast<geom::Point&>(g);
        if (!p.isEmpty()) {
            Coordinate c = p.coordinate();
            shift(&c);
            p.setCoordinate(c);
        }
        break;
    }
    case GeometryType::LineString: {
        auto& l = static_cast<geom::LineString&>(g);
        auto coords = l.coordinates();
        for (Coordinate& c : coords) shift(&c);
        l.setCoordinates(coords);
        break;
    }
    case GeometryType::Polygon: {
        auto& p = static_cast<geom::Polygon&>(g);
        auto rings = p.rings();
        for (auto& ring : rings) {
            for (Coordinate& c : ring) shift(&c);
        }
        p.setRings(rings);
        break;
    }
    case GeometryType::MultiPoint: {
        auto& mp = static_cast<geom::MultiPoint&>(g);
        auto coords = mp.coordinates();
        for (Coordinate& c : coords) shift(&c);
        mp.setCoordinates(coords);
        break;
    }
    case GeometryType::MultiLineString: {
        auto& ml = static_cast<geom::MultiLineString&>(g);
        auto lines = ml.lines();
        for (auto& line : lines) {
            for (Coordinate& c : line) shift(&c);
        }
        ml.setLines(lines);
        break;
    }
    case GeometryType::MultiPolygon: {
        auto& mp = static_cast<geom::MultiPolygon&>(g);
        auto polys = mp.polygons();
        for (auto& poly : polys) {
            for (auto& ring : poly) {
                for (Coordinate& c : ring) shift(&c);
            }
        }
        mp.setPolygons(polys);
        break;
    }
    case GeometryType::Circle: {
        auto& c = static_cast<geom::Circle&>(g);
        Coordinate cc = c.center();
        shift(&cc);
        c.setCenter(cc);
        break;
    }
    case GeometryType::GeometryCollection: {
        auto& gc = static_cast<geom::GeometryCollection&>(g);
        for (auto& child : gc.geometries()) {
            if (child) translateGeometry(*child, dx, dy);
        }
        break;
    }
    default:
        break;
    }
}

} // namespace

ModifyInteraction::ModifyInteraction(source::VectorSource* target, QObject* parent)
    : Interaction(parent)
    , target_(target)
{
}

void ModifyInteraction::setSource(source::VectorSource* source)
{
    target_ = source;
}

source::VectorSource* ModifyInteraction::source() const
{
    return target_.data();
}

bool ModifyInteraction::findVertex(const QPointF& pixel, QString* featureId, int* ringIndex,
                                   int* pointIndex) const
{
    if (!map_ || !target_) {
        return false;
    }
    const double tolPx = std::max(0.0, tolerancePx_);
    double bestDist = tolPx + 1e-9;
    bool found = false;
    for (const auto& f : target_->features()) {
        if (!f || !f->geometry()) {
            continue;
        }
        const QPointF fp = map_->getPixelFromCoordinate(
            f->geometry()->closestPoint(map_->getCoordinateFromPixel(pixel)));
        Q_UNUSED(fp);
        auto& geom = *f->geometry();
        // Collect via const cast copy to test each vertex pixel distance.
        auto testGeometry = [&](const geom::Geometry& g) {
            switch (g.type()) {
            case GeometryType::Point: {
                const auto& p = static_cast<const geom::Point&>(g);
                if (p.isEmpty()) return;
                const QPointF vp = map_->getPixelFromCoordinate(p.coordinate());
                const double d = std::hypot(vp.x() - pixel.x(), vp.y() - pixel.y());
                if (d < bestDist) {
                    bestDist = d;
                    found = true;
                    *featureId = f->id();
                    *ringIndex = -1;
                    *pointIndex = 0;
                }
                break;
            }
            case GeometryType::LineString: {
                const auto& l = static_cast<const geom::LineString&>(g);
                for (int i = 0; i < l.coordinates().size(); ++i) {
                    const QPointF vp = map_->getPixelFromCoordinate(l.coordinates().at(i));
                    const double d = std::hypot(vp.x() - pixel.x(), vp.y() - pixel.y());
                    if (d < bestDist) {
                        bestDist = d;
                        found = true;
                        *featureId = f->id();
                        *ringIndex = -1;
                        *pointIndex = i;
                    }
                }
                break;
            }
            case GeometryType::Polygon: {
                const auto& p = static_cast<const geom::Polygon&>(g);
                for (int r = 0; r < p.rings().size(); ++r) {
                    for (int i = 0; i < p.rings().at(r).size(); ++i) {
                        const QPointF vp = map_->getPixelFromCoordinate(p.rings().at(r).at(i));
                        const double d = std::hypot(vp.x() - pixel.x(), vp.y() - pixel.y());
                        if (d < bestDist) {
                            bestDist = d;
                            found = true;
                            *featureId = f->id();
                            *ringIndex = r;
                            *pointIndex = i;
                        }
                    }
                }
                break;
            }
            case GeometryType::Circle: {
                const auto& c = static_cast<const geom::Circle&>(g);
                const QPointF vp = map_->getPixelFromCoordinate(c.center());
                const double d = std::hypot(vp.x() - pixel.x(), vp.y() - pixel.y());
                if (d < bestDist) {
                    bestDist = d;
                    found = true;
                    *featureId = f->id();
                    *ringIndex = -1;
                    *pointIndex = 0;
                }
                break;
            }
            default:
                break;
            }
        };
        testGeometry(geom);
    }
    return found;
}

bool ModifyInteraction::insertVertexAtMidpoint(const QPointF& pixel, QString* featureId,
                                               int* ringIndex, int* pointIndex)
{
    if (!map_ || !target_) {
        return false;
    }
    const double tolPx = std::max(6.0, tolerancePx_ * 0.85);
    double bestDist = tolPx + 1e-9;
    std::shared_ptr<Feature> bestFeature;
    int bestRing = -1;
    int bestInsertIdx = -1;
    Coordinate bestMid;

    auto testSegment = [&](const std::shared_ptr<Feature>& f, int ring, int insertIdx,
                           const Coordinate& a, const Coordinate& b) {
        const Coordinate mid((a.x + b.x) * 0.5, (a.y + b.y) * 0.5, (a.z + b.z) * 0.5);
        const QPointF mp = map_->getPixelFromCoordinate(mid);
        const double d = std::hypot(mp.x() - pixel.x(), mp.y() - pixel.y());
        if (d < bestDist) {
            bestDist = d;
            bestFeature = f;
            bestRing = ring;
            bestInsertIdx = insertIdx;
            bestMid = mid;
        }
    };

    for (const auto& f : target_->features()) {
        if (!f || !f->geometry()) {
            continue;
        }
        const geom::Geometry& g = *f->geometry();
        if (g.type() == GeometryType::LineString) {
            const auto& coords = static_cast<const geom::LineString&>(g).coordinates();
            for (int i = 0; i + 1 < coords.size(); ++i) {
                testSegment(f, -1, i + 1, coords.at(i), coords.at(i + 1));
            }
        } else if (g.type() == GeometryType::Polygon) {
            const auto& rings = static_cast<const geom::Polygon&>(g).rings();
            for (int r = 0; r < rings.size(); ++r) {
                const auto& ring = rings.at(r);
                const bool closed = ring.size() >= 3
                    && ring.first().distance2D(ring.last()) <= 1e-9;
                const int segCount = closed ? (ring.size() - 1) : (ring.size() - 1);
                for (int i = 0; i < segCount; ++i) {
                    testSegment(f, r, i + 1, ring.at(i), ring.at(i + 1));
                }
            }
        }
    }

    if (!bestFeature || !bestFeature->geometry()) {
        return false;
    }
    geom::Geometry& geom = *bestFeature->geometry();
    if (geom.type() == GeometryType::LineString) {
        auto& ls = static_cast<geom::LineString&>(geom);
        auto coords = ls.coordinates();
        if (bestInsertIdx < 0 || bestInsertIdx > coords.size()) {
            return false;
        }
        coords.insert(bestInsertIdx, bestMid);
        ls.setCoordinates(coords);
    } else if (geom.type() == GeometryType::Polygon) {
        auto& poly = static_cast<geom::Polygon&>(geom);
        auto rings = poly.rings();
        if (bestRing < 0 || bestRing >= rings.size()) {
            return false;
        }
        auto& ring = rings[bestRing];
        if (bestInsertIdx < 0 || bestInsertIdx > ring.size()) {
            return false;
        }
        ring.insert(bestInsertIdx, bestMid);
        poly.setRings(rings);
    } else {
        return false;
    }

    *featureId = bestFeature->id();
    *ringIndex = bestRing;
    *pointIndex = bestInsertIdx;
    return true;
}

bool ModifyInteraction::deleteVertex(const QString& featureId, int ringIndex, int pointIndex)
{
    if (!target_) {
        return false;
    }
    auto f = target_->featureById(featureId);
    if (!f || !f->geometry()) {
        return false;
    }
    geom::Geometry& geom = *f->geometry();
    if (geom.type() == GeometryType::LineString) {
        auto& ls = static_cast<geom::LineString&>(geom);
        auto coords = ls.coordinates();
        if (coords.size() <= 2 || pointIndex < 0 || pointIndex >= coords.size()) {
            return false;
        }
        coords.removeAt(pointIndex);
        ls.setCoordinates(coords);
    } else if (geom.type() == GeometryType::Polygon) {
        auto& poly = static_cast<geom::Polygon&>(geom);
        auto rings = poly.rings();
        if (ringIndex < 0 || ringIndex >= rings.size()) {
            return false;
        }
        auto& ring = rings[ringIndex];
        const bool wasClosed = ring.size() >= 3
            && ring.first().distance2D(ring.last()) <= 1e-9;
        const int distinctCount = wasClosed ? (ring.size() - 1) : ring.size();
        if (distinctCount <= 3 || pointIndex < 0 || pointIndex >= ring.size()) {
            return false;
        }
        if (wasClosed && (pointIndex == 0 || pointIndex == ring.size() - 1)) {
            ring.removeAt(ring.size() - 1);
            ring.removeAt(0);
            ring.append(ring.first());
        } else {
            ring.removeAt(pointIndex);
        }
        poly.setRings(rings);
    } else {
        return false;
    }
    target_->notifyFeatureChanged(featureId);
    emit modifyChanged(featureId);
    emit modifyEnd(featureId);
    return true;
}

bool ModifyInteraction::handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                          Qt::KeyboardModifiers modifiers)
{
    if (!this->active() || !map_ || !target_) {
        return false;
    }
    if (button == Qt::RightButton) {
        QString id;
        int ring = -1;
        int index = -1;
        if (findVertex(pixel, &id, &ring, &index)) {
            return deleteVertex(id, ring, index);
        }
        return false;
    }
    if (button != Qt::LeftButton) {
        return false;
    }
    QString id;
    int ring = -1;
    int index = -1;
    if (findVertex(pixel, &id, &ring, &index)) {
        if (modifiers.testFlag(Qt::AltModifier)) {
            return deleteVertex(id, ring, index);
        }
        activeId_ = id;
        activeRing_ = ring;
        activePoint_ = index;
        dragging_ = true;
        emit modifyStart(activeId_);
        return true;
    }
    if (insertVertexAtMidpoint(pixel, &id, &ring, &index)) {
        activeId_ = id;
        activeRing_ = ring;
        activePoint_ = index;
        dragging_ = true;
        target_->notifyFeatureChanged(activeId_);
        emit modifyStart(activeId_);
        emit modifyChanged(activeId_);
        return true;
    }
    return false;
}

bool ModifyInteraction::handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers)
{
    if (!dragging_ || !map_ || !target_) {
        return false;
    }
    auto f = target_->featureById(activeId_);
    if (!f || !f->geometry()) {
        return false;
    }
    Coordinate target = map_->getCoordinateFromPixel(pixel);
    // Optional snapping to nearest vertex in snapSource within snap tolerance.
    if (snapSource_ && snapTolerancePx_ > 0.0) {
        double best = snapTolerancePx_ + 1e-9;
        for (const auto& sf : snapSource_->features()) {
            if (!sf || !sf->geometry()) continue;
            const double tolWorld = snapTolerancePx_ * map_->view()->resolution();
            const Coordinate c = sf->geometry()->closestPoint(target);
            // Snap only to vertices.
            auto test = [&](const Coordinate& v) {
                const QPointF vp = map_->getPixelFromCoordinate(v);
                const double d = std::hypot(vp.x() - pixel.x(), vp.y() - pixel.y());
                if (d < best) {
                    best = d;
                    target = v;
                }
            };
            switch (sf->geometry()->type()) {
            case GeometryType::Point:
                test(static_cast<const geom::Point*>(sf->geometry().get())->coordinate());
                break;
            case GeometryType::LineString:
                for (const Coordinate& v :
                     static_cast<const geom::LineString*>(sf->geometry().get())->coordinates()) {
                    test(v);
                }
                break;
            case GeometryType::Polygon:
                for (const auto& r :
                     static_cast<const geom::Polygon*>(sf->geometry().get())->rings()) {
                    for (const Coordinate& v : r) test(v);
                }
                break;
            default:
                break;
            }
            Q_UNUSED(c);
            Q_UNUSED(tolWorld);
        }
    }
    geom::Geometry& geom = *f->geometry();
    if (geom.type() == GeometryType::Point) {
        static_cast<geom::Point&>(geom).setCoordinate(target);
    } else if (geom.type() == GeometryType::LineString) {
        auto& l = static_cast<geom::LineString&>(geom);
        auto coords = l.coordinates();
        if (activePoint_ >= 0 && activePoint_ < coords.size()) {
            coords[activePoint_] = target;
            l.setCoordinates(coords);
        }
    } else if (geom.type() == GeometryType::Polygon) {
        auto& p = static_cast<geom::Polygon&>(geom);
        auto rings = p.rings();
        if (activeRing_ >= 0 && activeRing_ < rings.size() && activePoint_ >= 0
            && activePoint_ < rings[activeRing_].size()) {
            auto& ring = rings[activeRing_];
            const bool wasClosed = ring.size() >= 3
                && ring.first().distance2D(ring.last()) <= 1e-9;
            ring[activePoint_] = target;
            if (wasClosed) {
                if (activePoint_ == 0) {
                    ring[ring.size() - 1] = target;
                } else if (activePoint_ == ring.size() - 1) {
                    ring[0] = target;
                }
            }
            p.setRings(rings);
        }
    } else if (geom.type() == GeometryType::Circle) {
        static_cast<geom::Circle&>(geom).setCenter(target);
    }
    target_->notifyFeatureChanged(activeId_);
    emit modifyChanged(activeId_);
    return true;
}

bool ModifyInteraction::handlePointerUp(const QPointF&, Qt::MouseButton button,
                                        Qt::KeyboardModifiers)
{
    if (!dragging_ || button != Qt::LeftButton) {
        return false;
    }
    dragging_ = false;
    const QString id = activeId_;
    activeId_.clear();
    activeRing_ = -1;
    activePoint_ = -1;
    emit modifyEnd(id);
    return true;
}

TranslateInteraction::TranslateInteraction(source::VectorSource* target, QObject* parent)
    : Interaction(parent)
    , target_(target)
{
}

void TranslateInteraction::setSource(source::VectorSource* source)
{
    target_ = source;
}

source::VectorSource* TranslateInteraction::source() const
{
    return target_.data();
}

bool TranslateInteraction::handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                             Qt::KeyboardModifiers)
{
    if (!this->active() || !map_ || !target_ || button != Qt::LeftButton) {
        return false;
    }
    const Coordinate ground = map_->getCoordinateFromPixel(pixel);
    if (!ground.isFinite()) {
        return false;
    }
    const double tolWorld = tolerancePx_ * map_->view()->resolution();
    double best = tolWorld + 1e-9;
    std::shared_ptr<Feature> bestFeature;
    for (const auto& f : target_->features()) {
        if (!f || !f->geometry() || f->geometry()->isEmpty()) {
            continue;
        }
        const Coordinate c = f->geometry()->closestPoint(ground);
        if (c.isFinite()) {
            const double d = c.distance2D(ground);
            if (d < best) {
                best = d;
                bestFeature = f;
            }
        }
    }
    if (!bestFeature) {
        return false;
    }
    activeId_ = bestFeature->id();
    startGround_ = ground;
    originalGeometry_ = bestFeature->geometry()->clone();
    dragging_ = true;
    emit translateStart(activeId_);
    return true;
}

bool TranslateInteraction::handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers)
{
    if (!dragging_ || !map_ || !target_ || !originalGeometry_) {
        return false;
    }
    auto f = target_->featureById(activeId_);
    if (!f) {
        return false;
    }
    const Coordinate ground = map_->getCoordinateFromPixel(pixel);
    if (!ground.isFinite()) {
        return false;
    }
    std::unique_ptr<geom::Geometry> moved = originalGeometry_->clone();
    translateGeometry(*moved, ground.x - startGround_.x, ground.y - startGround_.y);
    std::shared_ptr<geom::Geometry> shared(std::move(moved));
    f->setGeometry(shared);
    target_->notifyFeatureChanged(activeId_);
    emit translateChanged(activeId_);
    return true;
}

bool TranslateInteraction::handlePointerUp(const QPointF&, Qt::MouseButton button,
                                           Qt::KeyboardModifiers)
{
    if (!dragging_ || button != Qt::LeftButton) {
        return false;
    }
    dragging_ = false;
    originalGeometry_.reset();
    const QString id = activeId_;
    activeId_.clear();
    emit translateEnd(id);
    return true;
}

// ---------------------------------------------------------------------------
// MeasureInteraction
// ---------------------------------------------------------------------------

namespace {
style::Style defaultMeasureStyle()
{
    style::Style s;
    s.fill = style::Fill{QColor(255, 193, 7, 60)};
    style::Stroke stroke;
    stroke.color = QColor(245, 124, 0, 240);
    stroke.width = 2.2f;
    stroke.lineDash = {8.0f, 5.0f};
    s.stroke = stroke;
    style::CircleStyle handle;
    handle.radius = 4.5f;
    handle.fill = style::Fill{QColor(255, 255, 255, 245)};
    handle.stroke = style::Stroke{QColor(245, 124, 0, 255), 2.0f};
    s.circle = handle;
    return s;
}
} // namespace

MeasureInteraction::MeasureInteraction(QObject* parent)
    : Interaction(parent)
    , sketchStyle_(defaultMeasureStyle())
{
}

void MeasureInteraction::setMode(MeasureMode mode)
{
    if (mode_ == mode) {
        return;
    }
    mode_ = mode;
    if (active_) {
        recompute();
    }
}

void MeasureInteraction::setGeodesic(bool enabled)
{
    if (geodesic_ == enabled) {
        return;
    }
    geodesic_ = enabled;
    if (active_) {
        recompute();
    }
}

void MeasureInteraction::setTargetSource(source::VectorSource* target)
{
    target_ = target;
}

void MeasureInteraction::reset()
{
    const bool wasActive = active_;
    active_ = false;
    vertices_.clear();
    sketch_.reset();
    value_ = 0.0;
    hasResult_ = false;
    unit_.clear();
    resultText_.clear();
    if (wasActive) {
        emit measureAborted();
        emit measureChanged();
    }
}

QString MeasureInteraction::projectionCode() const
{
    if (map_ && map_->view()) {
        return map_->view()->projectionCode();
    }
    return QStringLiteral("EPSG:3857");
}

bool MeasureInteraction::canFinish() const
{
    return mode_ == MeasureMode::Distance ? vertices_.size() >= 2 : vertices_.size() >= 3;
}

void MeasureInteraction::recompute()
{
    hasResult_ = false;
    value_ = 0.0;
    unit_.clear();
    resultText_.clear();
    if (vertices_.isEmpty()) {
        sketch_.reset();
        return;
    }
    const QString projCode = projectionCode();
    QVector<Coordinate> preview = vertices_;
    const bool hasCursor = cursor_.isFinite();
    const bool cursorDiffers = hasCursor
        && !cursor_.approximatelyEqual(vertices_.last(), 1e-9);
    auto formatDistance = [](double meters) {
        if (meters >= 1000.0) {
            return QStringLiteral("%1 km").arg(meters / 1000.0, 0, 'f', 3);
        }
        return QStringLiteral("%1 m").arg(meters, 0, 'f', 2);
    };
    auto formatArea = [](double sqMeters) {
        if (sqMeters >= 1000000.0) {
            return QStringLiteral("%1 km²").arg(sqMeters / 1000000.0, 0, 'f', 3);
        }
        return QStringLiteral("%1 m²").arg(sqMeters, 0, 'f', 1);
    };

    if (mode_ == MeasureMode::Distance) {
        if (hasCursor && cursorDiffers) {
            preview.append(cursor_);
        }
        if (preview.size() >= 2) {
            if (geodesic_) {
                value_ = sphere::getLength(preview, projCode);
                unit_ = QStringLiteral("m");
                resultText_ = QStringLiteral("距离 %1").arg(formatDistance(value_));
            } else {
                double total = 0.0;
                for (int i = 0; i + 1 < preview.size(); ++i) {
                    total += preview.at(i).distance2D(preview.at(i + 1));
                }
                value_ = total;
                unit_ = QStringLiteral("map-unit");
                resultText_ = QStringLiteral("距离 %1").arg(total, 0, 'f', 2);
            }
            hasResult_ = true;
        }
        if (preview.size() >= 2) {
            sketch_ = std::make_shared<geom::LineString>(preview);
        } else {
            sketch_.reset();
        }
    } else {
        if (hasCursor && cursorDiffers) {
            preview.append(cursor_);
        }
        if (preview.size() >= 3) {
            QVector<Coordinate> ring = preview;
            if (!ring.first().approximatelyEqual(ring.last(), 1e-12)) {
                ring.append(ring.first());
            }
            if (geodesic_) {
                value_ = sphere::getArea(QVector<QVector<Coordinate>>{ring}, projCode);
                unit_ = QStringLiteral("m2");
                resultText_ = QStringLiteral("面积 %1").arg(formatArea(value_));
            } else {
                value_ = std::abs(geom::signedArea(ring));
                unit_ = QStringLiteral("map-unit2");
                resultText_ = QStringLiteral("面积 %1").arg(value_, 0, 'f', 2);
            }
            hasResult_ = true;
            sketch_ = std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{ring});
        } else if (preview.size() == 2) {
            sketch_ = std::make_shared<geom::LineString>(preview);
        } else {
            sketch_.reset();
        }
    }
    // Keep sketch for any vertices (for point handle rendering).
    if (preview.size() == 1) {
        sketch_ = std::make_shared<geom::Point>(preview.first());
    }
}

std::shared_ptr<geom::Geometry> MeasureInteraction::sketch() const
{
    return sketch_;
}

bool MeasureInteraction::handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                                           Qt::KeyboardModifiers)
{
    if (!this->active() || !map_ || button != Qt::LeftButton) {
        return false;
    }
    const Coordinate c = map_->getCoordinateFromPixel(pixel);
    if (!c.isFinite()) {
        return false;
    }
    if (!active_) {
        active_ = true;
        vertices_.clear();
        emit measureStarted();
    }
    vertices_.append(c);
    cursor_ = c;
    recompute();
    emit measureChanged();
    return true;
}

bool MeasureInteraction::handlePointerMove(const QPointF& pixel, Qt::KeyboardModifiers)
{
    if (!active_ || !map_) {
        return false;
    }
    const Coordinate c = map_->getCoordinateFromPixel(pixel);
    if (!c.isFinite()) {
        return false;
    }
    cursor_ = c;
    recompute();
    emit measureChanged();
    return true;
}

bool MeasureInteraction::handlePointerUp(const QPointF&, Qt::MouseButton button,
                                         Qt::KeyboardModifiers)
{
    return active_ && button == Qt::LeftButton;
}

bool MeasureInteraction::handleDoubleClick(const QPointF&, Qt::MouseButton button,
                                           Qt::KeyboardModifiers)
{
    if (!active_ || button != Qt::LeftButton) {
        return false;
    }
    // 双击通常会在同一位置追加一个多余顶点，移除重复点后完成。
    if (vertices_.size() >= 2
        && vertices_.last().approximatelyEqual(vertices_.at(vertices_.size() - 2), 1e-9)) {
        vertices_.removeLast();
    }
    finish();
    return true;
}

bool MeasureInteraction::handleKey(int key, Qt::KeyboardModifiers)
{
    if (!active_) {
        return false;
    }
    if (key == Qt::Key_Escape) {
        reset();
        return true;
    }
    if (key == Qt::Key_Backspace || key == Qt::Key_Delete) {
        if (!vertices_.isEmpty()) {
            vertices_.removeLast();
            recompute();
            emit measureChanged();
        }
        return true;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
        finish();
        return true;
    }
    return false;
}

void MeasureInteraction::finish()
{
    if (!active_) {
        return;
    }
    recompute();
    if (!canFinish()) {
        reset();
        return;
    }
    QVector<Coordinate> pts = vertices_;
    double value = value_;
    QString unit = unit_;
    QString text = resultText_;
    if (mode_ == MeasureMode::Area && pts.size() >= 3) {
        if (!pts.first().approximatelyEqual(pts.last(), 1e-12)) {
            pts.append(pts.first());
        }
        QVector<QVector<Coordinate>> rings;
        rings.append(pts);
        QVector<Coordinate> ring = pts;
        if (geodesic_) {
            value = sphere::getArea(QVector<QVector<Coordinate>>{ring}, projectionCode());
            unit = QStringLiteral("m2");
        } else {
            value = std::abs(geom::signedArea(ring));
            unit = QStringLiteral("map-unit2");
        }
        if (target_ && !pts.isEmpty()) {
            auto f = std::make_shared<Feature>();
            f->setId(QStringLiteral("measure-%1").arg(vertices_.size()));
            f->setGeometry(std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{pts}));
            f->properties().insert(QStringLiteral("measure"), QStringLiteral("area"));
            f->properties().insert(QStringLiteral("value"), value);
            f->properties().insert(QStringLiteral("unit"), unit);
            f->properties().insert(QStringLiteral("label"), text);
            target_->addFeature(f);
        }
    } else {
        const QString projCode = projectionCode();
        if (geodesic_) {
            value = sphere::getLength(pts, projCode);
            unit = QStringLiteral("m");
        } else {
            double total = 0.0;
            for (int i = 0; i + 1 < pts.size(); ++i) {
                total += pts.at(i).distance2D(pts.at(i + 1));
            }
            value = total;
            unit = QStringLiteral("map-unit");
        }
        if (target_ && pts.size() >= 2) {
            auto f = std::make_shared<Feature>();
            f->setId(QStringLiteral("measure-%1").arg(vertices_.size()));
            f->setGeometry(std::make_shared<geom::LineString>(pts));
            f->properties().insert(QStringLiteral("measure"), QStringLiteral("distance"));
            f->properties().insert(QStringLiteral("value"), value);
            f->properties().insert(QStringLiteral("unit"), unit);
            f->properties().insert(QStringLiteral("label"), text);
            target_->addFeature(f);
        }
    }
    active_ = false;
    vertices_.clear();
    sketch_.reset();
    value_ = value;
    unit_ = unit;
    resultText_ = text;
    hasResult_ = true;
    emit measureChanged();
    emit measureFinished(value, unit, text);
}

} // namespace maplite

