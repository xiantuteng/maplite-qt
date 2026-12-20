#pragma once

#include "maplite/core/Map.h"

#include <QAbstractListModel>
#include <QPointer>

namespace maplite {
namespace qt {

class LayerListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Roles {
        LayerIdRole = Qt::UserRole + 1,
        LayerTypeRole,
        OpacityRole,
        ZIndexRole,
        NameRole
    };

    explicit LayerListModel(QObject* parent = nullptr);

    void setMap(Map* map);
    Map* map() const { return map_; }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool moveLayerUp(int row);
    bool moveLayerDown(int row);

public slots:
    void refresh();

private:
    QPointer<Map> map_;
};

} // namespace qt
} // namespace maplite
