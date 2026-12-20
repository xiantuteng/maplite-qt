#include "MainWindow.h"

#include "qtopenlayers/core/View.h"
#include "qtopenlayers/qt/LayerListModel.h"
#include "qtopenlayers/qt/MapWidget.h"
#include "qtopenlayers/source/XYZTileSource.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QLabel>
#include <QListView>
#include <QStatusBar>
#include <QToolBar>
#include <QToolTip>
#include <QWidget>
#include <cmath>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("QtOpenLayers Demo — 功能验证"));

    mapWidget_ = new ol::qt::MapWidget(this);
    setCentralWidget(mapWidget_);
    mapWidget_->flyTo(116.3974, 39.9093, 11.0, 50.0);
    mapWidget_->setBaseMapPreset(static_cast<int>(ol::source::BaseMapPreset::OfflineGrid));
    // Seed demo assets for interactive verification.
    mapWidget_->loadGeoJsonFile(QStringLiteral(QTOL_ASSETS_DIR "/vector/demo_features.geojson"));
    mapWidget_->loadTerrainFile(QStringLiteral(QTOL_ASSETS_DIR "/terrain/demo_mountain.asc"));
    mapWidget_->loadModelFile(QStringLiteral(QTOL_ASSETS_DIR "/models/landmark_tower.obj"),
                              116.3974, 39.9093);

    auto* toolbar = addToolBar(QStringLiteral("Main"));
    toolbar->addAction(QStringLiteral("2D/3D"), this, &MainWindow::onModeToggle);
    toolbar->addAction(QStringLiteral("Zoom+"), mapWidget_, &ol::qt::MapWidget::zoomIn);
    toolbar->addAction(QStringLiteral("Zoom-"), mapWidget_, &ol::qt::MapWidget::zoomOut);
    toolbar->addAction(QStringLiteral("加载地形"), this, &MainWindow::onLoadTerrain);
    toolbar->addAction(QStringLiteral("加载模型"), this, &MainWindow::onLoadModel);
    toolbar->addAction(QStringLiteral("飞行演示"), this, [this]() {
        const bool nearBeijing = std::abs(mapWidget_->centerLon() - 116.3974) < 1.0
            && std::abs(mapWidget_->centerLat() - 39.9093) < 1.0;
        if (nearBeijing) {
            mapWidget_->flyToAnimated(121.4737, 31.2304, 11.0, 50.0, 1800);
        } else {
            mapWidget_->flyToAnimated(116.3974, 39.9093, 11.0, 50.0, 1800);
        }
    });
    toolbar->addAction(QStringLiteral("重置视角"), this, [this]() {
        mapWidget_->setRotationDeg(0.0);
        mapWidget_->setPitchDeg(0.0);
    });

    baseMapCombo_ = new QComboBox(this);
    baseMapCombo_->addItem(QStringLiteral("Offline Grid"),
                           static_cast<int>(ol::source::BaseMapPreset::OfflineGrid));
    baseMapCombo_->addItem(QStringLiteral("OpenStreetMap"),
                           static_cast<int>(ol::source::BaseMapPreset::OpenStreetMap));
    baseMapCombo_->addItem(QStringLiteral("Esri Imagery"),
                           static_cast<int>(ol::source::BaseMapPreset::EsriWorldImagery));
    baseMapCombo_->addItem(QStringLiteral("ArcGIS Street"),
                           static_cast<int>(ol::source::BaseMapPreset::ArcGISWorldStreet));
    baseMapCombo_->addItem(QStringLiteral("MapLibre MVT (矢量瓦片)"),
                           static_cast<int>(ol::source::BaseMapPreset::MapLibreVector));
    baseMapCombo_->addItem(QStringLiteral("CARTO Voyager"),
                           static_cast<int>(ol::source::BaseMapPreset::CartoVoyager));
    toolbar->addWidget(new QLabel(QStringLiteral(" 底图: "), this));
    toolbar->addWidget(baseMapCombo_);
    connect(baseMapCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onBaseMapChanged);

    projectionCombo_ = new QComboBox(this);
    projectionCombo_->addItem(QStringLiteral("EPSG:3857"), QStringLiteral("EPSG:3857"));
    projectionCombo_->addItem(QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:4326"));
    projectionCombo_->addItem(QStringLiteral("EPSG:3395"), QStringLiteral("EPSG:3395"));
    projectionCombo_->addItem(QStringLiteral("EPSG:32650"), QStringLiteral("EPSG:32650"));
    toolbar->addWidget(new QLabel(QStringLiteral(" 投影: "), this));
    toolbar->addWidget(projectionCombo_);
    connect(projectionCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onProjectionChanged);

    auto* previewCheck = new QCheckBox(QStringLiteral("预览缓存"), this);
    previewCheck->setChecked(mapWidget_->tilePreviewEnabled());
    toolbar->addWidget(previewCheck);
    connect(previewCheck, &QCheckBox::toggled, mapWidget_, &ol::qt::MapWidget::setTilePreviewEnabled);

    auto* starCheck = new QCheckBox(QStringLiteral("星系交互"), this);
    starCheck->setChecked(mapWidget_->starFieldInteractive());
    toolbar->addWidget(starCheck);
    connect(starCheck, &QCheckBox::toggled, mapWidget_, &ol::qt::MapWidget::setStarFieldInteractive);

    auto* dock = new QDockWidget(QStringLiteral("图层"), this);
    layerView_ = new QListView(dock);
    layerModel_ = new ol::qt::LayerListModel(this);
    layerModel_->setMap(mapWidget_->map());
    layerView_->setModel(layerModel_);
    dock->setWidget(layerView_);
    addDockWidget(Qt::LeftDockWidgetArea, dock);

    statusLabel_ = new QLabel(QStringLiteral("就绪"), this);
    statusBar()->addWidget(statusLabel_, 1);

    connect(mapWidget_, &ol::qt::MapWidget::cursorGeoMoved, this, &MainWindow::onCursorMoved);
    connect(mapWidget_, &ol::qt::MapWidget::terrainLoaded, this, [this](const QString& path) {
        statusLabel_->setText(QStringLiteral("地形已加载: %1").arg(path));
        layerModel_->refresh();
    });
    connect(mapWidget_, &ol::qt::MapWidget::modelLoaded, this,
            [this](const QString& id, const QString& path) {
                Q_UNUSED(id);
                statusLabel_->setText(QStringLiteral("模型已加载: %1").arg(path));
                layerModel_->refresh();
            });
    connect(mapWidget_, &ol::qt::MapWidget::modelClicked, this,
            [this](const QString& id) {
                statusLabel_->setText(QStringLiteral("拾取模型: %1").arg(id));
            });
    connect(mapWidget_, &ol::qt::MapWidget::celestialHovered, this,
            [this](const QString& id, const QString& name, const QString& info) {
                if (id.isEmpty()) {
                    return;
                }
                statusLabel_->setText(QStringLiteral("星系: %1 — %2").arg(name, info));
            });
    connect(mapWidget_, &ol::qt::MapWidget::celestialClicked, this,
            [this](const QString& id, const QString& name, const QString& info) {
                Q_UNUSED(id);
                const QString text = QStringLiteral("%1\n%2").arg(name, info);
                statusLabel_->setText(QStringLiteral("已选中星系: %1 — %2").arg(name, info));
                QToolTip::showText(QCursor::pos(), text, mapWidget_);
            });
    layerModel_->refresh();
}

void MainWindow::onModeToggle()
{
    mapWidget_->toggleViewMode();
}

void MainWindow::onBaseMapChanged(int index)
{
    const int preset = baseMapCombo_->itemData(index).toInt();
    mapWidget_->setBaseMapPreset(preset);
    if (preset == static_cast<int>(ol::source::BaseMapPreset::MapLibreVector)
        && mapWidget_->zoom() > 5.0) {
        mapWidget_->setZoom(3.5);
    }
}

void MainWindow::onProjectionChanged(int index)
{
    const QString code = projectionCombo_->itemData(index).toString();
    mapWidget_->map()->view()->setProjection(code);
}

void MainWindow::onLoadTerrain()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 DEM (.asc)"),
        QStringLiteral(QTOL_ASSETS_DIR "/terrain"),
        QStringLiteral("ASCII Grid (*.asc);;All (*)"));
    if (!path.isEmpty()) {
        mapWidget_->loadTerrainFile(path);
    }
}

void MainWindow::onLoadModel()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 3D 模型"),
        QStringLiteral(QTOL_ASSETS_DIR "/models"),
        QStringLiteral("Models (*.obj *.glb *.gltf *.fbx);;All (*)"));
    if (!path.isEmpty()) {
        mapWidget_->loadModelFile(path, mapWidget_->centerLon(), mapWidget_->centerLat());
    }
}

void MainWindow::onCursorMoved(double lon, double lat, double elev)
{
    statusLabel_->setText(QStringLiteral("Lon %1  Lat %2  Elev %3 m  Zoom %4  Pitch %5°  Rot %6°  Mode %7")
                              .arg(lon, 0, 'f', 5)
                              .arg(lat, 0, 'f', 5)
                              .arg(elev, 0, 'f', 1)
                              .arg(mapWidget_->zoom(), 0, 'f', 2)
                              .arg(mapWidget_->pitchDeg(), 0, 'f', 1)
                              .arg(mapWidget_->rotationDeg(), 0, 'f', 1)
                              .arg(mapWidget_->viewMode() == ol::ViewMode::Mode3D ? "3D" : "2D"));
}
