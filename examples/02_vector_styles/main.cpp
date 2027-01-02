#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/GeoJsonFormat.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QFile>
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
    window.setWindowTitle(QStringLiteral("MapLiteQt 示例 02：矢量要素、GeoJSON 与符号样式"));
    window.resize(1100, 740);

    auto* mapWidget = new maplite::qt::MapWidget(&window);
    window.setCentralWidget(mapWidget);
    mapWidget->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    mapWidget->setCenterLon(116.40);
    mapWidget->setCenterLat(39.91);
    mapWidget->setZoom(11.5);

    // 1. 创建矢量数据源与图层
    auto* vectorSource = new maplite::source::VectorSource(mapWidget);
    auto vectorLayer = std::make_shared<maplite::layer::VectorLayer>();
    vectorLayer->setId(QStringLiteral("demo-vector-style"));
    vectorLayer->setName(QStringLiteral("矢量符号演示"));
    vectorLayer->setZIndex(10);
    vectorLayer->setSource(vectorSource);
    mapWidget->map()->addLayer(vectorLayer);

    using maplite::proj::fromLonLat;

    // 2. 点要素 A：圆形符号 + 描边光晕文字
    auto ptCircle = std::make_shared<maplite::Feature>(
        QStringLiteral("pt-circle"),
        std::make_shared<maplite::geom::Point>(fromLonLat(116.36, 39.92)));
    ptCircle->properties().insert(QStringLiteral("name"), QStringLiteral("圆形监测点"));
    {
        maplite::style::Style s;
        s.fill.reset();
        s.stroke.reset();
        maplite::style::CircleStyle circle;
        circle.radius = 11.0f;
        circle.fill = maplite::style::Fill{QColor(33, 150, 243, 220)};
        circle.stroke = maplite::style::Stroke{Qt::white, 2.5f};
        s.circle = circle;

        maplite::style::TextStyle txt;
        txt.text = QStringLiteral("圆形监测点");
        txt.fontSize = 13.0f;
        txt.bold = true;
        txt.offsetY = -22.0;
        txt.fill = maplite::style::Fill{QColor(25, 45, 70)};
        txt.stroke = maplite::style::Stroke{Qt::white, 3.0f};
        s.text = txt;
        ptCircle->setStyle(s);
    }
    vectorSource->addFeature(ptCircle);

    // 3. 点要素 B：星形 RegularShapeStyle
    auto ptStar = std::make_shared<maplite::Feature>(
        QStringLiteral("pt-star"),
        std::make_shared<maplite::geom::Point>(fromLonLat(116.44, 39.92)));
    ptStar->properties().insert(QStringLiteral("name"), QStringLiteral("重点星标"));
    {
        maplite::style::Style s;
        s.fill.reset();
        s.stroke.reset();
        maplite::style::RegularShapeStyle star;
        star.shape = maplite::style::RegularShapeType::Star;
        star.radius = 15.0f;
        star.radius2 = 6.5f;
        star.fill = maplite::style::Fill{QColor(255, 193, 7, 240)};
        star.stroke = maplite::style::Stroke{QColor(183, 28, 28), 2.0f};
        s.regularShape = star;

        maplite::style::TextStyle txt;
        txt.text = QStringLiteral("重点星标");
        txt.offsetY = -26.0;
        txt.fill = maplite::style::Fill{QColor(120, 40, 20)};
        txt.stroke = maplite::style::Stroke{Qt::white, 3.0f};
        s.text = txt;
        ptStar->setStyle(s);
    }
    vectorSource->addFeature(ptStar);

    // 4. 线要素：虚线样式
    auto line = std::make_shared<maplite::Feature>(
        QStringLiteral("line-route"),
        std::make_shared<maplite::geom::LineString>(QVector<maplite::Coordinate>{
            fromLonLat(116.33, 39.88),
            fromLonLat(116.39, 39.90),
            fromLonLat(116.46, 39.89),
        }));
    {
        maplite::style::Style s;
        s.fill.reset();
        maplite::style::Stroke stroke;
        stroke.color = QColor(233, 30, 99, 230);
        stroke.width = 4.0f;
        stroke.lineDash = {12.0f, 6.0f};
        s.stroke = stroke;
        line->setStyle(s);
    }
    vectorSource->addFeature(line);

    // 5. 面要素：渐变填充 + 实线边框
    auto polygon = std::make_shared<maplite::Feature>(
        QStringLiteral("poly-zone"),
        std::make_shared<maplite::geom::Polygon>(QVector<QVector<maplite::Coordinate>>{{
            fromLonLat(116.36, 39.86),
            fromLonLat(116.43, 39.86),
            fromLonLat(116.43, 39.89),
            fromLonLat(116.36, 39.89),
            fromLonLat(116.36, 39.86),
        }}));
    {
        maplite::style::Style s;
        maplite::style::Fill fill;
        fill.gradientType = maplite::style::Fill::GradientType::Linear;
        fill.gradientStops = {
            {0.0, QColor(76, 175, 80, 120)},
            {1.0, QColor(0, 150, 136, 180)},
        };
        s.fill = fill;
        s.stroke = maplite::style::Stroke{QColor(0, 105, 92, 230), 2.5f};
        polygon->setStyle(s);
    }
    vectorSource->addFeature(polygon);

    // 6. 工具栏：运行时切换要素样式 / 加载内置 GeoJSON
    QToolBar* bar = window.addToolBar(QStringLiteral("样式操作"));
    auto* highlightBtn = new QPushButton(QStringLiteral("高亮圆形点"), bar);
    auto* resetBtn = new QPushButton(QStringLiteral("恢复圆形点样式"), bar);
    auto* loadGeoJsonBtn = new QPushButton(QStringLiteral("加载示例 GeoJSON"), bar);
    bar->addWidget(highlightBtn);
    bar->addWidget(resetBtn);
    bar->addWidget(loadGeoJsonBtn);

    QObject::connect(highlightBtn, &QPushButton::clicked, mapWidget, [vectorSource]() {
        maplite::style::Style s;
        s.fill.reset();
        s.stroke.reset();
        maplite::style::CircleStyle circle;
        circle.radius = 18.0f;
        circle.fill = maplite::style::Fill{QColor(244, 67, 54, 240)};
        circle.stroke = maplite::style::Stroke{Qt::yellow, 3.0f};
        s.circle = circle;
        vectorSource->setFeatureStyle(QStringLiteral("pt-circle"), s);
    });
    QObject::connect(resetBtn, &QPushButton::clicked, mapWidget, [vectorSource]() {
        vectorSource->clearFeatureStyle(QStringLiteral("pt-circle"));
    });

    // 为没有自带样式的 GeoJSON 要素设置图层级样式函数
    vectorLayer->setStyleFunction([](const maplite::Feature& f, double /*resolution*/) {
        maplite::style::Style s;
        if (f.geometry() && f.geometry()->type() == maplite::GeometryType::Point) {
            s.fill.reset();
            s.stroke.reset();
            maplite::style::CircleStyle c;
            c.radius = 8.0f;
            c.fill = maplite::style::Fill{QColor(103, 58, 183, 210)};
            c.stroke = maplite::style::Stroke{Qt::white, 2.0f};
            s.circle = c;
        }
        return s;
    });

    QObject::connect(loadGeoJsonBtn, &QPushButton::clicked, &window, [vectorSource, mapWidget, &window]() {
        const QString path = QStringLiteral(MLQT_ASSETS_DIR "/vector/demo_features.geojson");
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            window.statusBar()->showMessage(QStringLiteral("未找到示例文件: ") + path, 4000);
            return;
        }
        maplite::format::GeoJsonFormat fmt;
        const auto feats = fmt.readFeatures(file.readAll());
        vectorSource->addFeatures(feats);
        const auto ext = vectorSource->extent();
        if (ext.isValid()) {
            const auto sw = maplite::proj::toLonLat({ext.minX, ext.minY});
            const auto ne = maplite::proj::toLonLat({ext.maxX, ext.maxY});
            mapWidget->fitExtent(sw.x, sw.y, ne.x, ne.y);
        }
        window.statusBar()->showMessage(QStringLiteral("已加载 %1 个 GeoJSON 要素").arg(feats.size()), 4000);
    });

    QObject::connect(mapWidget, &maplite::qt::MapWidget::featureClicked,
                     &window, [&window](const QString& id) {
                         window.statusBar()->showMessage(QStringLiteral("点击要素 ID: ") + id, 3000);
                     });

    window.statusBar()->showMessage(QStringLiteral("提示：点击地图上的要素或使用工具栏按钮测试动态样式与 GeoJSON 加载"));
    window.show();
    return app.exec();
}
