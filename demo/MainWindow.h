#pragma once

#include <QColor>
#include <QMainWindow>
#include <memory>

namespace maplite {
class Feature;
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
    void onFeatureClicked(const QString& id);
    void onEditStyleChanged();
    void onClearFeatureStyle();

private:
    int editSymbolIndex() const;
    QColor editColor() const;
    float editSize() const;
    maplite::qt::MapWidget* mapWidget_ = nullptr;
    maplite::qt::LayerListModel* layerModel_ = nullptr;
    QListView* layerView_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QComboBox* baseMapCombo_ = nullptr;
    QComboBox* projectionCombo_ = nullptr;
    QComboBox* symbolCombo_ = nullptr;
    QComboBox* drawCombo_ = nullptr;
    QComboBox* editSymbolCombo_ = nullptr;
    QComboBox* editColorCombo_ = nullptr;
    QComboBox* editSizeCombo_ = nullptr;
    QLabel* selectedFeatureLabel_ = nullptr;
    std::shared_ptr<maplite::Feature> selectedFeature_;
    int drawCounter_ = 0;
};
