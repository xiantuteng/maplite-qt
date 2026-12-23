#include "maplite/qt/MapSyncGroup.h"

#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"
#include "maplite/qt/MapWidget.h"

#include <QSignalBlocker>
#include <algorithm>

namespace maplite {
namespace qt {

MapSyncGroup::MapSyncGroup(QObject* parent)
    : QObject(parent)
{
}

void MapSyncGroup::addMap(MapWidget* map)
{
    if (!map || !map->map() || !map->map()->view()) {
        return;
    }
    for (const auto& existing : maps_) {
        if (existing.data() == map) {
            return;
        }
    }
    maps_.append(map);
    View* view = map->map()->view();
    connect(view, &View::viewChanged, this, [this, map]() { onViewChanged(map); });
    connect(map, &QObject::destroyed, this, [this, map]() { removeMap(map); });
    emit memberAdded(map);
    // If there was already a member, align newcomer to the first map.
    if (maps_.size() > 1) {
        if (auto* first = maps_.first().data()) {
            if (first != map) {
                syncing_ = true;
                const View* src = first->map()->view();
                View* dst = view;
                const QSignalBlocker blocker(dst);
                dst->setCenter(src->center());
                dst->setZoom(src->zoom());
                if (syncRotation_) dst->setRotation(src->rotation());
                if (syncPitch_) dst->setPitch(src->pitch());
                if (syncProjection_) dst->setProjection(src->projectionCode());
                dst->setMode(src->mode());
                syncing_ = false;
                emit synchronized(first);
            }
        }
    }
}

void MapSyncGroup::removeMap(MapWidget* map)
{
    for (int i = 0; i < maps_.size(); ++i) {
        if (maps_.at(i).data() == map) {
            if (auto* m = maps_.at(i).data()) {
                if (m->map() && m->map()->view()) {
                    disconnect(m->map()->view(), nullptr, this, nullptr);
                }
            }
            maps_.removeAt(i);
            emit memberRemoved(map);
            return;
        }
    }
}

void MapSyncGroup::clear()
{
    const auto copy = maps_;
    for (const auto& ptr : copy) {
        removeMap(ptr.data());
    }
}

QVector<MapWidget*> MapSyncGroup::maps() const
{
    QVector<MapWidget*> out;
    for (const auto& m : maps_) {
        if (m.data()) out.append(m.data());
    }
    return out;
}

int MapSyncGroup::count() const
{
    int n = 0;
    for (const auto& m : maps_) {
        if (m) ++n;
    }
    return n;
}

void MapSyncGroup::onViewChanged(MapWidget* source)
{
    if (syncing_ || !source || !source->map() || !source->map()->view()) {
        return;
    }
    const View* src = source->map()->view();
    syncing_ = true;
    for (const auto& ptr : maps_) {
        MapWidget* dstWidget = ptr.data();
        if (!dstWidget || dstWidget == source || !dstWidget->map() || !dstWidget->map()->view()) {
            continue;
        }
        View* dst = dstWidget->map()->view();
        const QSignalBlocker blocker(dst);
        if (syncProjection_ && dst->projectionCode().compare(src->projectionCode(),
                                                             Qt::CaseInsensitive) != 0) {
            dst->setProjection(src->projectionCode());
        }
        dst->setCenter(src->center());
        dst->setZoom(src->zoom());
        if (syncRotation_) {
            dst->setRotation(src->rotation());
        }
        if (syncPitch_) {
            dst->setPitch(src->pitch());
        }
        dst->setMode(src->mode());
    }
    syncing_ = false;
    emit synchronized(source);
}

} // namespace qt
} // namespace maplite
