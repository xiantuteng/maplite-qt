#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QCheckBox>
#include <QMainWindow>
#include <QPushButton>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QToolBar>

int main(int argc, char* argv[])
{
    maplite::qt::configureHighDpi();
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("MapLiteQt 示例 05：三维地形、3D 模型与 3D Tiles"));
    window.resize(1160, 760);

    auto* mapWidget = new maplite::qt::MapWidget(&window);
    window.setCentralWidget(mapWidget);
    mapWidget->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    mapWidget->setCenterLon(116.40);
    mapWidget->setCenterLat(39.90);
    mapWidget->setZoom(12.0);
    mapWidget->setVerticalExaggeration(2.0);

    auto* status = window.statusBar();
    QToolBar* bar = window.addToolBar(QStringLiteral("三维功能"));

    auto* toggle3DBtn = new QPushButton(QStringLiteral("切换 2D / 3D"), bar);
    auto* terrainBtn = new QPushButton(QStringLiteral("加载本地 DEM"), bar);
    auto* modelBtn = new QPushButton(QStringLiteral("加载 3D 模型"), bar);
    auto* tiles3DBtn = new QPushButton(QStringLiteral("加载本地 3D Tiles"), bar);
    auto* clear3DBtn = new QPushButton(QStringLiteral("清除 3D Tiles"), bar);
    auto* starCheck = new QCheckBox(QStringLiteral("星空背景"), bar);

    bar->addWidget(toggle3DBtn);
    bar->addWidget(terrainBtn);
    bar->addWidget(modelBtn);
    bar->addWidget(tiles3DBtn);
    bar->addWidget(clear3DBtn);
    bar->addWidget(starCheck);

    QObject::connect(toggle3DBtn, &QPushButton::clicked, mapWidget, &maplite::qt::MapWidget::toggleViewMode);

    QObject::connect(terrainBtn, &QPushButton::clicked, mapWidget, [mapWidget, status]() {
        const QString path = QStringLiteral(MLQT_ASSETS_DIR "/terrain/demo_mountain.asc");
        if (mapWidget->loadTerrainFile(path)) {
            mapWidget->setViewMode(maplite::ViewMode::Mode3D);
            mapWidget->setPitchDeg(55.0);
            status->showMessage(QStringLiteral("已加载示例地形: ") + path);
        } else {
            status->showMessage(QStringLiteral("加载地形失败: ") + path);
        }
    });

    QObject::connect(modelBtn, &QPushButton::clicked, mapWidget, [mapWidget, status]() {
        const QString path = QStringLiteral(MLQT_ASSETS_DIR "/models/landmark_tower.obj");
        if (mapWidget->loadModelFile(path, mapWidget->centerLon(), mapWidget->centerLat())) {
            status->showMessage(QStringLiteral("已在当前视图中心加载模型"));
        } else {
            status->showMessage(QStringLiteral("加载模型失败: ") + path);
        }
    });

    QObject::connect(tiles3DBtn, &QPushButton::clicked, mapWidget, [mapWidget, status]() {
        const QString path = QStringLiteral(MLQT_ASSETS_DIR "/tiles3d/demo/tileset.json");
        if (mapWidget->load3DTiles(path, 116.40, 39.90)) {
            status->showMessage(QStringLiteral("正在加载 3D Tiles: ") + path);
        } else {
            status->showMessage(QStringLiteral("加载 3D Tiles 失败: ") + path);
        }
    });

    QObject::connect(clear3DBtn, &QPushButton::clicked, mapWidget, &maplite::qt::MapWidget::clear3DTiles);
    QObject::connect(starCheck, &QCheckBox::toggled, mapWidget, &maplite::qt::MapWidget::setStarFieldEnabled);

    QObject::connect(mapWidget, &maplite::qt::MapWidget::modelClicked, status, [status](const QString& id) {
        status->showMessage(QStringLiteral("拾取到 3D 模型: ") + id, 3000);
    });
    QObject::connect(mapWidget, &maplite::qt::MapWidget::tiles3DLoaded, status, [status](const QString& url, int count) {
        status->showMessage(QStringLiteral("3D Tiles 加载完成 (%1 个瓦片): %2").arg(count).arg(url), 4000);
    });
    QObject::connect(mapWidget, &maplite::qt::MapWidget::tiles3DLoadFailed, status, [status](const QString& err) {
        status->showMessage(QStringLiteral("3D Tiles 加载失败: ") + err, 5000);
    });
    QObject::connect(mapWidget, &maplite::qt::MapWidget::tiles3DClicked, status,
                     [status](const QString& layerId, const QString& tileId, double lon, double lat, double elev) {
                         status->showMessage(
                             QStringLiteral("3D Tiles 拾取 [%1/%2]: %3, %4, %5 m")
                                 .arg(layerId, tileId)
                                 .arg(lon, 0, 'f', 5)
                                 .arg(lat, 0, 'f', 5)
                                 .arg(elev, 0, 'f', 1),
                             4000);
                     });

    status->showMessage(QStringLiteral("提示：在 3D 模式下按住右键拖动可调整视角俯仰角与方位角"));
    window.show();
    return app.exec();
}
