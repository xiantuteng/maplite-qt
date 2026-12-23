#pragma once

#include <QObject>
#include <QPointer>
#include <QVector>

namespace maplite {
class View;
namespace qt {

class MapWidget;

/**
 * 多地图视图联动组（REQ-UI-04）：同步 center/zoom/rotation/pitch/mode/projection。
 * 内部防止反馈循环；成员销毁时自动移除。
 */
class MapSyncGroup : public QObject {
    Q_OBJECT
public:
    explicit MapSyncGroup(QObject* parent = nullptr);
    ~MapSyncGroup() override = default;

    void addMap(MapWidget* map);
    void removeMap(MapWidget* map);
    void clear();
    QVector<MapWidget*> maps() const;
    int count() const;

    bool syncRotation() const { return syncRotation_; }
    void setSyncRotation(bool enabled) { syncRotation_ = enabled; }
    bool syncPitch() const { return syncPitch_; }
    void setSyncPitch(bool enabled) { syncPitch_ = enabled; }
    bool syncProjection() const { return syncProjection_; }
    void setSyncProjection(bool enabled) { syncProjection_ = enabled; }

signals:
    void memberAdded(MapWidget* map);
    void memberRemoved(MapWidget* map);
    void synchronized(MapWidget* source);

private:
    void onViewChanged(MapWidget* source);

    QVector<QPointer<MapWidget>> maps_;
    bool syncing_ = false;
    bool syncRotation_ = true;
    bool syncPitch_ = true;
    bool syncProjection_ = true;
};

} // namespace qt
} // namespace maplite
