#pragma once

#include <QMainWindow>

namespace maplite {
namespace qt {
class MapWidget;
class LayerListModel;
}
}

class QCheckBox;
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
    void onSymbolModeChanged(int index);
    void onDrawModeChanged(int index);

private:
    maplite::qt::MapWidget* mapWidget_ = nullptr;
    maplite::qt::LayerListModel* layerModel_ = nullptr;
    QListView* layerView_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QComboBox* baseMapCombo_ = nullptr;
    QComboBox* projectionCombo_ = nullptr;
    QComboBox* symbolCombo_ = nullptr;
    QComboBox* drawCombo_ = nullptr;
    int drawCounter_ = 0;
};
