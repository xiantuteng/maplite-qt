#include "maplite/qt/LayerListModel.h"

namespace maplite {
namespace qt {

LayerListModel::LayerListModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

void LayerListModel::setMap(Map* map)
{
    beginResetModel();
    if (map_) {
        disconnect(map_, nullptr, this, nullptr);
    }
    map_ = map;
    if (map_) {
        connect(map_, &Map::layersChanged, this, &LayerListModel::refresh);
    }
    endResetModel();
}

void LayerListModel::refresh()
{
    beginResetModel();
    endResetModel();
}

int LayerListModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid() || !map_) {
        return 0;
    }
    return map_->layerCount();
}

QVariant LayerListModel::data(const QModelIndex& index, int role) const
{
    if (!map_ || !index.isValid() || index.row() < 0 || index.row() >= map_->layerCount()) {
        return QVariant();
    }
    const auto layer = map_->layerAt(index.row());
    if (!layer) {
        return QVariant();
    }

    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return layer->name().isEmpty() ? layer->id() : layer->name();
    case Qt::CheckStateRole:
        return layer->visible() ? Qt::Checked : Qt::Unchecked;
    case LayerIdRole:
        return layer->id();
    case LayerTypeRole:
        return static_cast<int>(layer->layerType());
    case OpacityRole:
        return layer->opacity();
    case ZIndexRole:
        return layer->zIndex();
    default:
        return QVariant();
    }
}

bool LayerListModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (!map_ || !index.isValid()) {
        return false;
    }
    const auto layer = map_->layerAt(index.row());
    if (!layer) {
        return false;
    }

    if (role == Qt::CheckStateRole) {
        layer->setVisible(value.toInt() == Qt::Checked);
        emit dataChanged(index, index, {Qt::CheckStateRole});
        return true;
    }
    if (role == OpacityRole) {
        layer->setOpacity(value.toDouble());
        emit dataChanged(index, index, {OpacityRole});
        return true;
    }
    if (role == NameRole || role == Qt::EditRole) {
        layer->setName(value.toString());
        emit dataChanged(index, index, {Qt::DisplayRole, NameRole});
        return true;
    }
    return false;
}

Qt::ItemFlags LayerListModel::flags(const QModelIndex& index) const
{
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable | Qt::ItemIsEditable;
}

QHash<int, QByteArray> LayerListModel::roleNames() const
{
    return {
        {Qt::DisplayRole, "display"},
        {Qt::CheckStateRole, "check"},
        {LayerIdRole, "layerId"},
        {LayerTypeRole, "layerType"},
        {OpacityRole, "opacity"},
        {ZIndexRole, "zIndex"},
        {NameRole, "name"},
    };
}

bool LayerListModel::moveLayerUp(int row)
{
    if (!map_ || row <= 0 || row >= map_->layerCount()) {
        return false;
    }
    auto a = map_->layerAt(row);
    auto b = map_->layerAt(row - 1);
    if (!a || !b) {
        return false;
    }
    const int za = a->zIndex();
    a->setZIndex(b->zIndex());
    b->setZIndex(za);
    refresh();
    return true;
}

bool LayerListModel::moveLayerDown(int row)
{
    if (!map_ || row < 0 || row + 1 >= map_->layerCount()) {
        return false;
    }
    return moveLayerUp(row + 1);
}

} // namespace qt
} // namespace maplite
