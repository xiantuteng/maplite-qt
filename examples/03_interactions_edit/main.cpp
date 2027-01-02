#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QMainWindow>
#include <QPushButton>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QToolBar>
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
    window.setWindowTitle(QStringLiteral("MapLiteQt 示例 03：绘制、选择、顶点编辑、平移与测量"));
    window.resize(1120, 740);

    auto* mapWidget = new maplite::qt::MapWidget(&window);
    window.setCentralWidget(mapWidget);
    mapWidget->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    mapWidget->setCenterLon(116.40);
    mapWidget->setCenterLat(39.90);
    mapWidget->setZoom(11.0);

    // 创建可编辑矢量图层
    auto* source = new maplite::source::VectorSource(mapWidget);
    auto layer = std::make_shared<maplite::layer::VectorLayer>();
    layer->setId(QStringLiteral("edit-layer"));
    layer->setName(QStringLiteral("交互编辑图层"));
    layer->setZIndex(10);
    layer->setSource(source);
    mapWidget->map()->addLayer(layer);

    // 预置一个多边形，方便直接体验编辑与平移
    using maplite::proj::fromLonLat;
    auto seedPoly = std::make_shared<maplite::Feature>(
        QStringLiteral("seed-poly"),
        std::make_shared<maplite::geom::Polygon>(QVector<QVector<maplite::Coordinate>>{{
            fromLonLat(116.36, 39.88),
            fromLonLat(116.44, 39.88),
            fromLonLat(116.44, 39.93),
            fromLonLat(116.36, 39.93),
            fromLonLat(116.36, 39.88),
        }}));
    source->addFeature(seedPoly);

    // 定义各类互斥交互（默认均关闭，通过工具栏切换）
    auto select = std::make_shared<maplite::SelectInteraction>();
    auto drawPoly = std::make_shared<maplite::DrawInteraction>(source, maplite::DrawType::Polygon);
    auto drawLine = std::make_shared<maplite::DrawInteraction>(source, maplite::DrawType::LineString);
    auto modify = std::make_shared<maplite::ModifyInteraction>(source);
    auto translate = std::make_shared<maplite::TranslateInteraction>(source);
    auto measureDist = std::make_shared<maplite::MeasureInteraction>();
    measureDist->setMode(maplite::MeasureMode::Distance);
    measureDist->setGeodesic(true);
    auto measureArea = std::make_shared<maplite::MeasureInteraction>();
    measureArea->setMode(maplite::MeasureMode::Area);
    measureArea->setGeodesic(true);

    const QVector<std::shared_ptr<maplite::Interaction>> all = {
        select, drawPoly, drawLine, modify, translate, measureDist, measureArea
    };
    for (const auto& it : all) {
        it->setActive(false);
        mapWidget->map()->addInteraction(it);
    }

    auto activateOnly = [all, mapWidget](const std::shared_ptr<maplite::Interaction>& target) {
        for (const auto& it : all) {
            it->setActive(it == target);
        }
        mapWidget->requestRender();
    };

    auto* status = window.statusBar();
    QObject::connect(select.get(), &maplite::SelectInteraction::selectionChanged, &window, [select, status]() {
        status->showMessage(QStringLiteral("已选中 %1 个要素").arg(select->selectedFeatures().size()));
    });
    QObject::connect(drawPoly.get(), &maplite::DrawInteraction::drawEnd, &window, [status](std::shared_ptr<maplite::Feature> f) {
        status->showMessage(QStringLiteral("多边形绘制完成: ") + (f ? f->id() : QString()));
    });
    QObject::connect(drawLine.get(), &maplite::DrawInteraction::drawEnd, &window, [status](std::shared_ptr<maplite::Feature> f) {
        status->showMessage(QStringLiteral("折线绘制完成: ") + (f ? f->id() : QString()));
    });
    QObject::connect(modify.get(), &maplite::ModifyInteraction::modifyEnd, &window, [status](const QString& id) {
        status->showMessage(QStringLiteral("已完成顶点编辑: ") + id);
    });
    QObject::connect(translate.get(), &maplite::TranslateInteraction::translateEnd, &window, [status](const QString& id) {
        status->showMessage(QStringLiteral("已完成要素平移: ") + id);
    });
    QObject::connect(measureDist.get(), &maplite::MeasureInteraction::measureChanged, &window, [measureDist, status]() {
        if (measureDist->hasResult()) {
            status->showMessage(QStringLiteral("测距结果: ") + measureDist->resultText());
        }
    });
    QObject::connect(measureArea.get(), &maplite::MeasureInteraction::measureChanged, &window, [measureArea, status]() {
        if (measureArea->hasResult()) {
            status->showMessage(QStringLiteral("测面结果: ") + measureArea->resultText());
        }
    });

    QToolBar* bar = window.addToolBar(QStringLiteral("交互模式"));
    auto addModeBtn = [bar, activateOnly, status](const QString& label,
                                                  const std::shared_ptr<maplite::Interaction>& it,
                                                  const QString& tip) {
        auto* btn = new QPushButton(label, bar);
        bar->addWidget(btn);
        QObject::connect(btn, &QPushButton::clicked, [activateOnly, it, status, tip]() {
            activateOnly(it);
            status->showMessage(tip);
        });
    };

    addModeBtn(QStringLiteral("浏览模式"), nullptr, QStringLiteral("普通拖拽平移、滚轮缩放"));
    addModeBtn(QStringLiteral("选择要素"), select, QStringLiteral("单击要素进行选择"));
    addModeBtn(QStringLiteral("绘制折线"), drawLine, QStringLiteral("单击加点，双击或回车完成，Esc 取消"));
    addModeBtn(QStringLiteral("绘制多边形"), drawPoly, QStringLiteral("单击加点，双击或回车完成，Esc 取消"));
    addModeBtn(QStringLiteral("顶点编辑"), modify, QStringLiteral("拖动现有要素顶点修改几何形状"));
    addModeBtn(QStringLiteral("平移要素"), translate, QStringLiteral("拖动整个要素平移"));
    addModeBtn(QStringLiteral("大地测距"), measureDist, QStringLiteral("单击加点测量球面距离，双击结束"));
    addModeBtn(QStringLiteral("大地测面"), measureArea, QStringLiteral("单击加点测量球面面积，双击结束"));

    status->showMessage(QStringLiteral("当前为浏览模式，请点击上方按钮体验交互工具"));
    window.show();
    return app.exec();
}
