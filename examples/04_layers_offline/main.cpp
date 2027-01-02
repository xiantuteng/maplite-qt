#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/layer/GpuPointLayer.h"
#include "maplite/layer/HeatmapLayer.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/ClusterSource.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QCheckBox>
#include <QDockWidget>
#include <QListView>
#include <QMainWindow>
#include <QPushButton>
#include <QSlider>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <cmath>
#include <memory>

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
    window.setWindowTitle(QStringLiteral("MapLiteQt 示例 04：多图层、聚簇、热力图与 GPU 批量点"));
    window.resize(1200, 760);

    auto* mapWidget = new maplite::qt::MapWidget(&window);
    window.setCentralWidget(mapWidget);
    mapWidget->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    mapWidget->setCenterLon(116.40);
    mapWidget->setCenterLat(39.90);
    mapWidget->setZoom(10.0);

    using maplite::proj::fromLonLat;

    // 1. 原始点数据源（用于聚簇 + 热力图）
    auto* rawPoints = new maplite::source::VectorSource(mapWidget);
    for (int i = 0; i < 60; ++i) {
        const double angle = i * 0.45;
        const double radius = 0.02 + (i % 10) * 0.015;
        const double lon = 116.40 + std::cos(angle) * radius;
        const double lat = 39.90 + std::sin(angle) * radius * 0.8;
        auto f = std::make_shared<maplite::Feature>(
            QStringLiteral("pt-%1").arg(i),
            std::make_shared<maplite::geom::Point>(fromLonLat(lon, lat)));
        f->properties().insert(QStringLiteral("weight"), 0.2 + (i % 5) * 0.2);
        rawPoints->addFeature(f);
    }

    // 2. 点聚合图层（随 View 分辨率自动重算）
    auto* clusterSource = new maplite::source::ClusterSource(mapWidget);
    clusterSource->setSource(rawPoints);
    clusterSource->setDistancePx(36.0);
    clusterSource->attachToView(mapWidget->map()->view());
    auto clusterLayer = std::make_shared<maplite::layer::VectorLayer>();
    clusterLayer->setId(QStringLiteral("cluster-layer"));
    clusterLayer->setName(QStringLiteral("点聚合图层"));
    clusterLayer->setZIndex(12);
    clusterLayer->setSource(clusterSource);
    clusterLayer->setStyleFunction([](const maplite::Feature& f, double) {
        const int count = f.property(QStringLiteral("features"), 1).toInt();
        maplite::style::Style s;
        s.fill.reset();
        s.stroke.reset();
        maplite::style::CircleStyle c;
        c.radius = count > 1 ? static_cast<float>(10.0 + std::min(count, 16)) : 7.0f;
        c.fill = maplite::style::Fill{count > 1 ? QColor(255, 87, 34, 220) : QColor(33, 150, 243, 220)};
        c.stroke = maplite::style::Stroke{Qt::white, 2.0f};
        s.circle = c;
        if (count > 1) {
            maplite::style::TextStyle t;
            t.text = QString::number(count);
            t.fill = maplite::style::Fill{Qt::white};
            t.bold = true;
            s.text = t;
        }
        return s;
    });
    mapWidget->map()->addLayer(clusterLayer);

    // 3. 热力图图层
    auto heatmapLayer = std::make_shared<maplite::layer::HeatmapLayer>();
    heatmapLayer->setId(QStringLiteral("heatmap-layer"));
    heatmapLayer->setName(QStringLiteral("密度热力图"));
    heatmapLayer->setZIndex(8);
    heatmapLayer->setOpacity(0.75);
    heatmapLayer->setRadiusPx(28);
    heatmapLayer->setBlur(0.6);
    heatmapLayer->setWeightProperty(QStringLiteral("weight"));
    heatmapLayer->setSource(rawPoints);
    mapWidget->map()->addLayer(heatmapLayer);

    // 4. GPU 批量点图层
    auto gpuLayer = std::make_shared<maplite::layer::GpuPointLayer>();
    gpuLayer->setId(QStringLiteral("gpu-points"));
    gpuLayer->setName(QStringLiteral("GPU 批量点"));
    gpuLayer->setZIndex(14);
    QVector<maplite::GpuPoint> gpuPts;
    gpuPts.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        const double lon = 116.20 + (i % 40) * 0.01;
        const double lat = 39.75 + (i / 40) * 0.012;
        gpuPts.push_back({fromLonLat(lon, lat), QColor(0, 188, 212, 180), 6.0f});
    }
    gpuLayer->setPoints(gpuPts);
    gpuLayer->setVisible(false);
    mapWidget->map()->addLayer(gpuLayer);

    // 5. 右侧图层面板（绑定 LayerListModel）
    auto* dock = new QDockWidget(QStringLiteral("图层管理"), &window);
    auto* panel = new QWidget(dock);
    auto* layout = new QVBoxLayout(panel);
    auto* listView = new QListView(panel);
    auto* model = new maplite::qt::LayerListModel(listView);
    model->setMap(mapWidget->map());
    listView->setModel(model);
    layout->addWidget(listView);

    auto* upBtn = new QPushButton(QStringLiteral("上移图层"), panel);
    auto* downBtn = new QPushButton(QStringLiteral("下移图层"), panel);
    layout->addWidget(upBtn);
    layout->addWidget(downBtn);
    QObject::connect(upBtn, &QPushButton::clicked, [listView, model]() {
        model->moveLayerUp(listView->currentIndex().row());
    });
    QObject::connect(downBtn, &QPushButton::clicked, [listView, model]() {
        model->moveLayerDown(listView->currentIndex().row());
    });
    dock->setWidget(panel);
    window.addDockWidget(Qt::RightDockWidgetArea, dock);

    // 6. 工具栏：卷帘演示
    QToolBar* bar = window.addToolBar(QStringLiteral("图层效果"));
    auto* swipeCheck = new QCheckBox(QStringLiteral("热力图卷帘"), bar);
    auto* swipeSlider = new QSlider(Qt::Horizontal, bar);
    swipeSlider->setRange(10, 90);
    swipeSlider->setValue(50);
    swipeSlider->setMaximumWidth(160);
    bar->addWidget(swipeCheck);
    bar->addWidget(swipeSlider);

    auto updateSwipe = [mapWidget, swipeCheck, swipeSlider]() {
        if (swipeCheck->isChecked()) {
            mapWidget->setLayerSwipe(QStringLiteral("heatmap-layer"),
                                     swipeSlider->value() / 100.0,
                                     Qt::Vertical);
        } else {
            mapWidget->clearLayerClipping(QStringLiteral("heatmap-layer"));
        }
    };
    QObject::connect(swipeCheck, &QCheckBox::toggled, mapWidget, updateSwipe);
    QObject::connect(swipeSlider, &QSlider::valueChanged, mapWidget, updateSwipe);

    window.statusBar()->showMessage(QStringLiteral("右侧可勾选显隐、双击重命名或调整图层顺序"));
    window.show();
    return app.exec();
}
