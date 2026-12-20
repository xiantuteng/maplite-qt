#pragma once

#include <QMainWindow>

namespace ol {
namespace qt {
class MapWidget;
class LayerListModel;
}
}

class QLabel;
class QComboBox;
class QListView;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

private slots:
    void onModeToggle();
    void onBaseMapChanged(int index);
    void onLoadTerrain();
    void onLoadModel();
    void onCursorMoved(double lon, double lat, double elev);
    void onProjectionChanged(int index);

private:
    ol::qt::MapWidget* mapWidget_ = nullptr;
    ol::qt::LayerListModel* layerModel_ = nullptr;
    QListView* layerView_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QComboBox* baseMapCombo_ = nullptr;
    QComboBox* projectionCombo_ = nullptr;
};
