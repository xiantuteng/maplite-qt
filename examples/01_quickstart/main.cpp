#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QComboBox>
#include <QMainWindow>
#include <QPushButton>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QToolBar>

int main(int argc, char* argv[])
{
    // 1. 启用 Qt 5 高分屏缩放（Qt 6 默认启用，QtCompat 内部自动区分版本）
    maplite::qt::configureHighDpi();

    // 2. 在创建 QApplication 之前设置 OpenGL 3.3 Core Profile（macOS 必需）
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("MapLiteQt 示例 01：快速开始"));
    window.resize(1024, 700);

    // 3. 创建地图控件
    auto* mapWidget = new maplite::qt::MapWidget(&window);
    window.setCentralWidget(mapWidget);

    // 配置默认底图（如无网络将自动降级为内置程序化离线网格底图）
    mapWidget->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OpenStreetMap));
    mapWidget->setCenterLon(116.3974);
    mapWidget->setCenterLat(39.9093);
    mapWidget->setZoom(11.0);
    mapWidget->setFpsDisplayEnabled(true);

    // 4. 简单工具栏：底图切换、飞行定位、缩放
    QToolBar* bar = window.addToolBar(QStringLiteral("操作"));
    auto* presetCombo = new QComboBox(bar);
    presetCombo->addItem(QStringLiteral("OpenStreetMap"), static_cast<int>(maplite::source::BaseMapPreset::OpenStreetMap));
    presetCombo->addItem(QStringLiteral("Esri 卫星影像"), static_cast<int>(maplite::source::BaseMapPreset::EsriWorldImagery));
    presetCombo->addItem(QStringLiteral("ArcGIS 街道图"), static_cast<int>(maplite::source::BaseMapPreset::ArcGISWorldStreet));
    presetCombo->addItem(QStringLiteral("离线网格底图"), static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    bar->addWidget(presetCombo);
    QObject::connect(presetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                     mapWidget, [mapWidget, presetCombo](int idx) {
                         mapWidget->setBaseMapPreset(presetCombo->itemData(idx).toInt());
                     });

    bar->addSeparator();
    auto* flyBeijing = new QPushButton(QStringLiteral("飞往北京"), bar);
    auto* flyShanghai = new QPushButton(QStringLiteral("飞往上海"), bar);
    auto* zoomInBtn = new QPushButton(QStringLiteral("放大 +"), bar);
    auto* zoomOutBtn = new QPushButton(QStringLiteral("缩小 -"), bar);
    bar->addWidget(flyBeijing);
    bar->addWidget(flyShanghai);
    bar->addWidget(zoomInBtn);
    bar->addWidget(zoomOutBtn);

    QObject::connect(flyBeijing, &QPushButton::clicked, mapWidget, [mapWidget]() {
        mapWidget->flyToAnimated(116.3974, 39.9093, 12.0, 0.0, 1200);
    });
    QObject::connect(flyShanghai, &QPushButton::clicked, mapWidget, [mapWidget]() {
        mapWidget->flyToAnimated(121.4737, 31.2304, 12.0, 0.0, 1200);
    });
    QObject::connect(zoomInBtn, &QPushButton::clicked, mapWidget, &maplite::qt::MapWidget::zoomIn);
    QObject::connect(zoomOutBtn, &QPushButton::clicked, mapWidget, &maplite::qt::MapWidget::zoomOut);

    // 5. 状态栏显示实时光标经纬度、高程和点击坐标
    auto* status = window.statusBar();
    QObject::connect(mapWidget, &maplite::qt::MapWidget::cursorGeoMoved,
                     status, [status, mapWidget](double lon, double lat, double elev) {
                         status->showMessage(
                             QStringLiteral("经度: %1  纬度: %2  高程: %3 m  缩放: %4")
                                 .arg(lon, 0, 'f', 5)
                                 .arg(lat, 0, 'f', 5)
                                 .arg(elev, 0, 'f', 1)
                                 .arg(mapWidget->zoom(), 0, 'f', 2));
                     });
    QObject::connect(mapWidget, &maplite::qt::MapWidget::mapClicked,
                     status, [status](double lon, double lat, double elev) {
                         status->showMessage(
                             QStringLiteral("已点击 -> 经度: %1  纬度: %2  高程: %3 m")
                                 .arg(lon, 0, 'f', 5)
                                 .arg(lat, 0, 'f', 5)
                                 .arg(elev, 0, 'f', 1),
                             3000);
                     });

    window.show();
    return app.exec();
}
