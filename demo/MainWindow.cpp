#include "MainWindow.h"

#include "maplite/core/View.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/XYZTileSource.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QInputDialog>
#include <QLabel>
#include <QListView>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QToolBar>
#include <QToolTip>
#include <QWidget>
#include <cmath>

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("MapLiteQt Demo — 功能验证"));

    mapWidget_ = new maplite::qt::MapWidget(this);
    setCentralWidget(mapWidget_);
    mapWidget_->flyTo(116.3974, 39.9093, 11.0, 50.0);
    mapWidget_->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    // Seed demo assets for interactive verification.
    mapWidget_->loadGeoJsonFile(QStringLiteral(MLQT_ASSETS_DIR "/vector/demo_features.geojson"));
    mapWidget_->setVerticalExaggeration(5.0);
    mapWidget_->setOnlineTerrainEnabled(true);
    mapWidget_->loadModelFile(QStringLiteral(MLQT_ASSETS_DIR "/models/landmark_tower.obj"),
                              116.3974, 39.9093);

    auto* toolbar = addToolBar(QStringLiteral("Main"));
    toolbar->addAction(QStringLiteral("2D/3D"), this, &MainWindow::onModeToggle);
    toolbar->addAction(QStringLiteral("Zoom+"), mapWidget_, &maplite::qt::MapWidget::zoomIn);
    toolbar->addAction(QStringLiteral("Zoom-"), mapWidget_, &maplite::qt::MapWidget::zoomOut);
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
                           static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    baseMapCombo_->addItem(QStringLiteral("OpenStreetMap"),
                           static_cast<int>(maplite::source::BaseMapPreset::OpenStreetMap));
    baseMapCombo_->addItem(QStringLiteral("Esri Imagery"),
                           static_cast<int>(maplite::source::BaseMapPreset::EsriWorldImagery));
    baseMapCombo_->addItem(QStringLiteral("ArcGIS Street"),
                           static_cast<int>(maplite::source::BaseMapPreset::ArcGISWorldStreet));
    baseMapCombo_->addItem(QStringLiteral("MapLibre MVT (矢量瓦片)"),
                           static_cast<int>(maplite::source::BaseMapPreset::MapLibreVector));
    baseMapCombo_->addItem(QStringLiteral("OSM Shortbread (矢量瓦片)"),
                           static_cast<int>(maplite::source::BaseMapPreset::OsmVector));
    baseMapCombo_->addItem(QStringLiteral("MapTiler v3 (矢量瓦片)"),
                           static_cast<int>(maplite::source::BaseMapPreset::MapTilerVector));
    baseMapCombo_->addItem(QStringLiteral("MapTiler v4 (base-v4)"),
                           static_cast<int>(maplite::source::BaseMapPreset::MapTilerV4Vector));
    baseMapCombo_->addItem(QStringLiteral("CARTO Voyager"),
                           static_cast<int>(maplite::source::BaseMapPreset::CartoVoyager));
    baseMapCombo_->addItem(QStringLiteral("Thunderforest Cycle (@2x)"), -1);
    toolbar->addWidget(new QLabel(QStringLiteral(" 底图: "), this));
    toolbar->addWidget(baseMapCombo_);
    connect(baseMapCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onBaseMapChanged);

    auto* scaleCombo = new QComboBox(this);
    scaleCombo->addItem(QStringLiteral("自动"), 0);
    scaleCombo->addItem(QStringLiteral("100%"), 100);
    scaleCombo->addItem(QStringLiteral("125%"), 125);
    scaleCombo->addItem(QStringLiteral("150%"), 150);
    scaleCombo->addItem(QStringLiteral("200%"), 200);
    toolbar->addWidget(new QLabel(QStringLiteral(" 显示倍率: "), this));
    toolbar->addWidget(scaleCombo);
    connect(scaleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this, scaleCombo](int index) {
                mapWidget_->setDisplayScalePercent(scaleCombo->itemData(index).toInt());
            });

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
    connect(previewCheck, &QCheckBox::toggled, mapWidget_, &maplite::qt::MapWidget::setTilePreviewEnabled);

    auto* starCheck = new QCheckBox(QStringLiteral("星系交互"), this);
    starCheck->setChecked(mapWidget_->starFieldInteractive());
    toolbar->addWidget(starCheck);
    connect(starCheck, &QCheckBox::toggled, mapWidget_, &maplite::qt::MapWidget::setStarFieldInteractive);

    auto* labelCheck = new QCheckBox(QStringLiteral("清晰文字"), this);
    labelCheck->setChecked(mapWidget_->screenSpaceLabelsEnabled());
    toolbar->addWidget(labelCheck);
    connect(labelCheck, &QCheckBox::toggled, mapWidget_,
            &maplite::qt::MapWidget::setScreenSpaceLabelsEnabled);

    auto* onlineTerrainCheck = new QCheckBox(QStringLiteral("在线高程"), this);
    onlineTerrainCheck->setToolTip(QStringLiteral("启用 AWS Terrarium 全球在线高程服务（2D 晕渲叠加 / 3D 地形起伏）"));
    onlineTerrainCheck->setChecked(mapWidget_->onlineTerrainEnabled());
    toolbar->addWidget(onlineTerrainCheck);
    connect(onlineTerrainCheck, &QCheckBox::toggled, mapWidget_,
            &maplite::qt::MapWidget::setOnlineTerrainEnabled);
    connect(mapWidget_, &maplite::qt::MapWidget::onlineTerrainChanged, this,
            [this, onlineTerrainCheck](bool enabled) {
                if (onlineTerrainCheck->isChecked() != enabled) {
                    const QSignalBlocker blocker(onlineTerrainCheck);
                    onlineTerrainCheck->setChecked(enabled);
                }
                statusLabel_->setText(enabled ? QStringLiteral("全球在线高程已启用 (AWS Terrarium)")
                                              : QStringLiteral("全球在线高程已关闭"));
                layerModel_->refresh();
            });

    auto* exagCombo = new QComboBox(this);
    exagCombo->addItem(QStringLiteral("1x"), 1.0);
    exagCombo->addItem(QStringLiteral("3x"), 3.0);
    exagCombo->addItem(QStringLiteral("5x"), 5.0);
    exagCombo->addItem(QStringLiteral("10x"), 10.0);
    exagCombo->addItem(QStringLiteral("20x"), 20.0);
    exagCombo->setCurrentIndex(2); // 5x default
    toolbar->addWidget(new QLabel(QStringLiteral(" 高程夸张: "), this));
    toolbar->addWidget(exagCombo);
    connect(exagCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this, exagCombo](int index) {
                mapWidget_->setVerticalExaggeration(exagCombo->itemData(index).toDouble());
            });

    auto* dock = new QDockWidget(QStringLiteral("图层"), this);
    layerView_ = new QListView(dock);
    layerModel_ = new maplite::qt::LayerListModel(this);
    layerModel_->setMap(mapWidget_->map());
    layerView_->setModel(layerModel_);
    dock->setWidget(layerView_);
    addDockWidget(Qt::LeftDockWidgetArea, dock);

    statusLabel_ = new QLabel(QStringLiteral("就绪"), this);
    statusBar()->addWidget(statusLabel_, 1);

    connect(mapWidget_, &maplite::qt::MapWidget::cursorGeoMoved, this, &MainWindow::onCursorMoved);
    connect(mapWidget_, &maplite::qt::MapWidget::terrainLoaded, this, [this](const QString& path) {
        statusLabel_->setText(QStringLiteral("地形已加载: %1").arg(path));
        layerModel_->refresh();
    });
    connect(mapWidget_, &maplite::qt::MapWidget::modelLoaded, this,
            [this](const QString& id, const QString& path) {
                Q_UNUSED(id);
                statusLabel_->setText(QStringLiteral("模型已加载: %1").arg(path));
                layerModel_->refresh();
            });
    connect(mapWidget_, &maplite::qt::MapWidget::modelClicked, this,
            [this](const QString& id) {
                statusLabel_->setText(QStringLiteral("拾取模型: %1").arg(id));
            });
    connect(mapWidget_, &maplite::qt::MapWidget::celestialHovered, this,
            [this](const QString& id, const QString& name, const QString& info) {
                if (id.isEmpty()) {
                    return;
                }
                statusLabel_->setText(QStringLiteral("星系: %1 — %2").arg(name, info));
            });
    connect(mapWidget_, &maplite::qt::MapWidget::celestialClicked, this,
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
    if (preset < 0) {
        mapWidget_->baseMapSource()->setUrlTemplate(QStringLiteral(
            "https://api.thunderforest.com/cycle/{z}/{x}/{y}@2x.png?apikey=6e5478c8a4f54c779f85573c0e399391"));
        return;
    }
    const bool isMapTiler =
        preset == static_cast<int>(maplite::source::BaseMapPreset::MapTilerVector)
        || preset == static_cast<int>(maplite::source::BaseMapPreset::MapTilerV4Vector);
    if (isMapTiler) {
        QString key = mapWidget_->baseMapSource()->apiKey();
        if (key.isEmpty()) {
            key = qEnvironmentVariable("MAPLITE_MAPTILER_KEY").trimmed();
        }
        if (key.isEmpty()) {
            bool ok = false;
            key = QInputDialog::getText(
                      this, QStringLiteral("MapTiler API Key"),
                      QStringLiteral("请输入 MapTiler API Key:"),
                      QLineEdit::Normal, QString(), &ok)
                      .trimmed();
            if (!ok || key.isEmpty()) {
                statusLabel_->setText(QStringLiteral("未提供 MapTiler API Key，将显示占位网格"));
            }
        }
        mapWidget_->baseMapSource()->setApiKey(key);
    }
    mapWidget_->setBaseMapPreset(preset);
    if (preset == static_cast<int>(maplite::source::BaseMapPreset::MapLibreVector)
        && mapWidget_->zoom() > 5.0) {
        mapWidget_->setZoom(3.5);
    } else if (preset == static_cast<int>(maplite::source::BaseMapPreset::OsmVector)) {
        mapWidget_->flyTo(111.76366, 30.15311, 14.0, 0.0);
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
        QStringLiteral(MLQT_ASSETS_DIR "/terrain"),
        QStringLiteral("ASCII Grid (*.asc);;All (*)"));
    if (!path.isEmpty()) {
        mapWidget_->loadTerrainFile(path);
    }
}

void MainWindow::onLoadModel()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 3D 模型"),
        QStringLiteral(MLQT_ASSETS_DIR "/models"),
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
                              .arg(mapWidget_->viewMode() == maplite::ViewMode::Mode3D ? "3D" : "2D"));
}
