#pragma once

#include <QColor>
#include <QMainWindow>
#include <QString>
#include <QVector>
#include <functional>
#include <memory>

namespace maplite {
class Feature;
namespace qt {
class MapWidget;
class LayerListModel;
}
}

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QSlider;
class QTimer;
class QToolButton;
class QVBoxLayout;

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
    void onLayerSelectionChanged();
    void onLayerOpacityChanged(int value);
    void onLayerMoveUp();
    void onLayerMoveDown();
    void onRemoveLayer();
    void onClearExampleLayers();
    void onDemoSearchChanged(const QString& text);
    void onScaleLineToggled(bool checked);
    void onDiskCacheToggled(bool checked);

private:
    struct DemoSection {
        QToolButton* header = nullptr;
        QWidget* body = nullptr;
        QVBoxLayout* layout = nullptr;
        bool filterable = true;
        bool hasMatches = true;
    };
    struct DemoEntry {
        QPushButton* button = nullptr;
        DemoSection* section = nullptr;
        QString haystack;
        QString code;
        QString title;
        QString usage;
        QString exclusiveGroup;
        std::function<void()> action;
        std::function<void()> exitAction;
    };

    void buildUi();
    QWidget* createLeftPanel();
    QWidget* createRightPanel();
    void buildQuickControls();
    DemoSection* addSection(const QString& title, bool filterable = true);
    QPushButton* addDemoButton(DemoSection* section, const QString& code, const QString& title,
                               const QString& description, std::function<void()> action,
                               const QString& usage = QString(),
                               std::function<void()> exitAction = {},
                               const QString& exclusiveGroup = QString());
    void runDemoEntry(DemoEntry* entry);
    void exitActiveDemo();
    void exitAllDemos();
    void updateDemoHint();
    int removeDemoFeatures(const QString& tag);
    void resetVectorLayerStyle();
    void removeExampleLayer(const QString& id);
    void addSectionDemos();
    void addViewDemos();
    void addLayerDemos();
    void addSourceDemos();
    void addRasterDemos();
    void addDataDemos();
    void addStyleDemos();
    void addInteractionDemos();
    void addControlDemos();
    void addExportDemos();
    void add3DDemos();
    void addSymbolDrawSection();
    void updateSectionVisibility(DemoSection* section);
    void applyDemoFilter(const QString& text);
    void setStatus(const QString& text);
    void refreshLayerPanel();
    void updateLayerPanelInfo();
    int selectedLayerRow() const;
    QString layerTypeName(int type) const;

    int editSymbolIndex() const;
    QColor editColor() const;
    float editSize() const;

    maplite::qt::MapWidget* mapWidget_ = nullptr;
    maplite::qt::LayerListModel* layerModel_ = nullptr;
    QListView* layerView_ = nullptr;
    QLabel* statusLabel_ = nullptr;
    QLabel* layerCountLabel_ = nullptr;
    QLabel* layerInfoLabel_ = nullptr;
    QLabel* opacityValueLabel_ = nullptr;
    QSlider* opacitySlider_ = nullptr;
    QPushButton* layerMoveUpButton_ = nullptr;
    QPushButton* layerMoveDownButton_ = nullptr;
    QPushButton* layerRemoveButton_ = nullptr;
    QLineEdit* searchEdit_ = nullptr;
    QLabel* demoCountLabel_ = nullptr;
    QFrame* demoHintBox_ = nullptr;
    QLabel* demoHintTitle_ = nullptr;
    QLabel* demoHintUsage_ = nullptr;
    QPushButton* exitDemoButton_ = nullptr;
    QPushButton* exitAllDemosButton_ = nullptr;
    QVBoxLayout* sectionsLayout_ = nullptr;
    QComboBox* baseMapCombo_ = nullptr;
    QComboBox* projectionCombo_ = nullptr;
    QComboBox* scaleCombo_ = nullptr;
    QComboBox* exagCombo_ = nullptr;
    QComboBox* symbolCombo_ = nullptr;
    QComboBox* drawCombo_ = nullptr;
    QComboBox* editSymbolCombo_ = nullptr;
    QComboBox* editColorCombo_ = nullptr;
    QComboBox* editSizeCombo_ = nullptr;
    QLabel* selectedFeatureLabel_ = nullptr;
    QCheckBox* previewCheck_ = nullptr;
    QCheckBox* labelCheck_ = nullptr;
    QCheckBox* onlineTerrainCheck_ = nullptr;
    QCheckBox* fpsCheck_ = nullptr;
    QCheckBox* scaleCheck_ = nullptr;
    QCheckBox* diskCacheCheck_ = nullptr;
    QCheckBox* starFieldCheck_ = nullptr;
    QCheckBox* starInteractiveCheck_ = nullptr;
    QCheckBox* dragPanCheck_ = nullptr;
    QCheckBox* dragRotateCheck_ = nullptr;
    QCheckBox* wheelZoomCheck_ = nullptr;
    QCheckBox* doubleClickZoomCheck_ = nullptr;
    QCheckBox* keyboardCheck_ = nullptr;
    QCheckBox* inertiaCheck_ = nullptr;

    QVector<DemoSection*> sections_;
    QVector<DemoEntry*> entries_;
    QVector<DemoEntry*> activeDemos_;
    DemoEntry* currentEntry_ = nullptr;
    QTimer* windAnimTimer_ = nullptr;
    QString lastLoadedModelId_;

    std::shared_ptr<maplite::Feature> selectedFeature_;
    int drawCounter_ = 0;
    int orientationStep_ = 0;
    bool clipDemoActive_ = false;
    bool customHitActive_ = false;
    bool mapboxDemoActive_ = false;
};
