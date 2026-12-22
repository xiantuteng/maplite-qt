#include "MainWindow.h"

#include "maplite/core/View.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/XYZTileSource.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QInputDialog>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QListView>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QToolBar>
#include <QToolTip>
#include <QWidget>
#include <algorithm>
#include <cmath>


namespace {

maplite::style::Style textLabelStyle(const QString& text, double offsetY, bool linePlacement)
{
    maplite::style::Style s;
    s.fill.reset();
    s.stroke.reset();
    maplite::style::TextStyle t;
    t.text = text;
    t.fontSize = 12.0f;
    t.bold = true;
    t.fill = maplite::style::Fill{QColor(22, 42, 72)};
    maplite::style::Stroke halo;
    halo.color = QColor(255, 255, 255, 235);
    halo.width = 3.0f;
    t.stroke = halo;
    t.textAlign = maplite::style::TextAlign::Center;
    t.textBaseline = maplite::style::TextBaseline::Middle;
    t.offsetY = offsetY;
    t.placement = linePlacement ? maplite::style::TextPlacement::LineString
                                : maplite::style::TextPlacement::Point;
    s.text = t;
    return s;
}

QImage hatchPatternImage()
{
    QImage img(14, 14, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(42, 150, 96, 150), 3.0, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(-3, 16), QPointF(16, -3));
    p.drawLine(QPointF(4, 20), QPointF(20, 4));
    p.end();
    return img;
}

maplite::style::MultiStyleFunction combinedSymbolStyles()
{
    return [pattern = hatchPatternImage()](const maplite::Feature& feature, double) {
        using namespace maplite;
        style::StyleList styles;
        const auto geom = feature.geometry();
        if (!geom) {
            return styles;
        }
        const QString name = feature.property(QStringLiteral("name")).toString();
        switch (geom->type()) {
        case GeometryType::Point:
        case GeometryType::MultiPoint: {
            style::Style iconStyle;
            iconStyle.fill.reset();
            iconStyle.stroke.reset();
            style::IconStyle icon;
            icon.src = QStringLiteral(MLQT_ASSETS_DIR "/vector/marker_pin.png");
            icon.scale = 0.55f;
            icon.anchor = QPointF(0.5, 1.0);
            iconStyle.icon = icon;
            styles.append(iconStyle);
            if (!name.isEmpty()) {
                styles.append(textLabelStyle(name, -44.0, false));
            }
            break;
        }
        case GeometryType::LineString:
        case GeometryType::MultiLineString: {
            style::Style casing;
            casing.fill.reset();
            casing.stroke = style::Stroke{QColor(18, 84, 160, 72), 7.0f, {}, Qt::RoundCap,
                                          Qt::RoundJoin};
            styles.append(casing);
            style::Style core;
            core.fill.reset();
            style::Stroke stroke;
            stroke.color = QColor(28, 132, 235);
            stroke.width = 2.6f;
            stroke.lineDash = {10.0f, 6.0f};
            stroke.lineCap = Qt::RoundCap;
            core.stroke = stroke;
            styles.append(core);
            if (!name.isEmpty()) {
                styles.append(textLabelStyle(name, 0.0, true));
            }
            break;
        }
        case GeometryType::Polygon:
        case GeometryType::MultiPolygon:
        case GeometryType::Circle: {
            style::Style area;
            style::Fill fill;
            fill.color = QColor(58, 168, 104, 80);
            fill.pattern = pattern;
            area.fill = fill;
            style::Stroke outline;
            outline.color = QColor(22, 110, 66, 230);
            outline.width = 2.2f;
            outline.lineDash = {7.0f, 4.0f};
            area.stroke = outline;
            styles.append(area);
            if (!name.isEmpty()) {
                style::Style label = textLabelStyle(name, 0.0, false);
                if (label.text) {
                    style::Fill bg;
                    bg.color = QColor(255, 255, 255, 205);
                    label.text->backgroundFill = bg;
                    label.text->padding = QSizeF(5.0, 2.0);
                }
                styles.append(label);
            }
            break;
        }
        default:
            break;
        }
        return styles;
    };
}

maplite::style::MultiStyleFunction geometricSymbolStyles()
{
    return [](const maplite::Feature& feature, double) {
        using namespace maplite;
        style::StyleList styles;
        const auto geom = feature.geometry();
        if (!geom) {
            return styles;
        }
        const QString name = feature.property(QStringLiteral("name")).toString();
        switch (geom->type()) {
        case GeometryType::Point:
        case GeometryType::MultiPoint: {
            style::Style starStyle;
            starStyle.fill.reset();
            starStyle.stroke.reset();
            style::RegularShapeStyle star;
            star.shape = style::RegularShapeType::Star;
            star.radius = 13.0f;
            star.radius2 = 5.5f;
            star.fill = style::Fill{QColor(255, 178, 28, 255)};
            style::Stroke starStroke;
            starStroke.color = QColor(138, 72, 0, 255);
            starStroke.width = 1.8f;
            star.stroke = starStroke;
            starStyle.regularShape = star;
            styles.append(starStyle);

            style::Style inner;
            inner.fill.reset();
            inner.stroke.reset();
            style::CircleStyle dot;
            dot.radius = 3.2f;
            dot.fill = style::Fill{QColor(255, 255, 255, 255)};
            dot.stroke = style::Stroke{QColor(138, 72, 0, 220), 1.2f};
            inner.circle = dot;
            styles.append(inner);
            if (!name.isEmpty()) {
                styles.append(textLabelStyle(name, -22.0, false));
            }
            break;
        }
        case GeometryType::LineString:
        case GeometryType::MultiLineString: {
            style::Style line;
            line.fill.reset();
            style::Stroke st;
            st.color = QColor(214, 92, 36);
            st.width = 3.0f;
            st.lineJoin = Qt::RoundJoin;
            line.stroke = st;
            styles.append(line);
            if (!name.isEmpty()) {
                styles.append(textLabelStyle(name, 0.0, true));
            }
            break;
        }
        case GeometryType::Polygon:
        case GeometryType::MultiPolygon:
        case GeometryType::Circle: {
            style::Style area;
            area.fill = style::Fill{QColor(66, 132, 208, 92)};
            area.stroke = style::Stroke{QColor(28, 82, 156, 235), 2.0f};
            styles.append(area);
            if (!name.isEmpty()) {
                styles.append(textLabelStyle(name, 0.0, false));
            }
            break;
        }
        default:
            break;
        }
        return styles;
    };
}

maplite::GeometryType geometryTypeForDraw(maplite::DrawType type)
{
    switch (type) {
    case maplite::DrawType::Point:
        return maplite::GeometryType::Point;
    case maplite::DrawType::LineString:
        return maplite::GeometryType::LineString;
    case maplite::DrawType::Polygon:
        return maplite::GeometryType::Polygon;
    case maplite::DrawType::Circle:
        return maplite::GeometryType::Circle;
    }
    return maplite::GeometryType::Point;
}

maplite::style::StyleList buildEditedStyleList(maplite::GeometryType geomType, const QString& name,
                                               int symbolIndex, const QColor& color, float size)
{
    using namespace maplite;
    style::StyleList styles;
    switch (geomType) {
    case GeometryType::Point:
    case GeometryType::MultiPoint: {
        style::Style sym;
        sym.fill.reset();
        sym.stroke.reset();
        double labelOffset = -(static_cast<double>(size) + 10.0);
        if (symbolIndex == 9) {
            style::IconStyle icon;
            icon.src = QStringLiteral(MLQT_ASSETS_DIR "/vector/marker_pin.png");
            icon.scale = size / 20.0f;
            icon.anchor = QPointF(0.5, 1.0);
            icon.color = color;
            sym.icon = icon;
            labelOffset = -(64.0 * static_cast<double>(icon.scale) + 8.0);
        } else if (symbolIndex == 0) {
            style::CircleStyle c;
            c.radius = size;
            c.fill = style::Fill{color};
            c.stroke = style::Stroke{QColor(255, 255, 255, 240), 2.0f};
            sym.circle = c;
        } else {
            static const style::RegularShapeType kShapes[] = {
                style::RegularShapeType::Square,
                style::RegularShapeType::Triangle,
                style::RegularShapeType::Diamond,
                style::RegularShapeType::Pentagon,
                style::RegularShapeType::Hexagon,
                style::RegularShapeType::Star,
                style::RegularShapeType::Cross,
                style::RegularShapeType::X,
            };
            const int idx = std::clamp(symbolIndex - 1, 0, 7);
            style::RegularShapeStyle rs;
            rs.shape = kShapes[idx];
            rs.radius = size;
            if (rs.shape == style::RegularShapeType::Star) {
                rs.radius2 = size * 0.42f;
            }
            rs.fill = style::Fill{color};
            rs.stroke = style::Stroke{QColor(255, 255, 255, 240), 1.8f};
            sym.regularShape = rs;
            labelOffset = -(static_cast<double>(size) + 10.0);
        }
        styles.append(sym);
        if (!name.isEmpty()) {
            styles.append(textLabelStyle(name, labelOffset, false));
        }
        break;
    }
    case GeometryType::LineString:
    case GeometryType::MultiLineString: {
        style::Style line;
        line.fill.reset();
        style::Stroke st;
        st.color = color;
        st.width = std::max(1.5f, size * 0.3f);
        st.lineCap = Qt::RoundCap;
        st.lineJoin = Qt::RoundJoin;
        line.stroke = st;
        styles.append(line);
        if (!name.isEmpty()) {
            styles.append(textLabelStyle(name, 0.0, true));
        }
        break;
    }
    case GeometryType::Polygon:
    case GeometryType::MultiPolygon:
    case GeometryType::Circle: {
        style::Style area;
        QColor fillColor = color;
        fillColor.setAlpha(90);
        area.fill = style::Fill{fillColor};
        style::Stroke outline;
        outline.color = color.darker(140);
        outline.width = std::max(1.5f, size * 0.22f);
        area.stroke = outline;
        styles.append(area);
        if (!name.isEmpty()) {
            styles.append(textLabelStyle(name, 0.0, false));
        }
        break;
    }
    default:
        break;
    }
    return styles;
}

} // namespace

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

    symbolCombo_ = new QComboBox(this);
    symbolCombo_->addItem(QStringLiteral("综合符号"), 0);
    symbolCombo_->addItem(QStringLiteral("几何符号"), 1);
    symbolCombo_->addItem(QStringLiteral("基础样式"), 2);
    toolbar->addWidget(new QLabel(QStringLiteral(" 要素符号: "), this));
    toolbar->addWidget(symbolCombo_);
    connect(symbolCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onSymbolModeChanged);

    drawCombo_ = new QComboBox(this);
    drawCombo_->addItem(QStringLiteral("浏览"), -1);
    drawCombo_->addItem(QStringLiteral("绘制点"), static_cast<int>(maplite::DrawType::Point));
    drawCombo_->addItem(QStringLiteral("绘制线"), static_cast<int>(maplite::DrawType::LineString));
    drawCombo_->addItem(QStringLiteral("绘制面"), static_cast<int>(maplite::DrawType::Polygon));
    drawCombo_->addItem(QStringLiteral("绘制圆"), static_cast<int>(maplite::DrawType::Circle));
    toolbar->addWidget(new QLabel(QStringLiteral(" 绘制: "), this));
    toolbar->addWidget(drawCombo_);
    connect(drawCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onDrawModeChanged);

    {
        auto* editBar = addToolBar(QStringLiteral("要素符号编辑"));
        editBar->setObjectName(QStringLiteral("feature-style-toolbar"));
        selectedFeatureLabel_ = new QLabel(QStringLiteral("选中: 无"), this);
        editBar->addWidget(selectedFeatureLabel_);
        editBar->addSeparator();

        editSymbolCombo_ = new QComboBox(this);
        editSymbolCombo_->addItem(QStringLiteral("圆形"), 0);
        editSymbolCombo_->addItem(QStringLiteral("方形"), 1);
        editSymbolCombo_->addItem(QStringLiteral("三角形"), 2);
        editSymbolCombo_->addItem(QStringLiteral("菱形"), 3);
        editSymbolCombo_->addItem(QStringLiteral("五边形"), 4);
        editSymbolCombo_->addItem(QStringLiteral("六边形"), 5);
        editSymbolCombo_->addItem(QStringLiteral("星形"), 6);
        editSymbolCombo_->addItem(QStringLiteral("十字"), 7);
        editSymbolCombo_->addItem(QStringLiteral("X"), 8);
        editSymbolCombo_->addItem(QStringLiteral("图标"), 9);
        editBar->addWidget(new QLabel(QStringLiteral(" 符号: "), this));
        editBar->addWidget(editSymbolCombo_);

        editColorCombo_ = new QComboBox(this);
        editColorCombo_->addItem(QStringLiteral("红"), QColor(229, 57, 53));
        editColorCombo_->addItem(QStringLiteral("蓝"), QColor(30, 136, 229));
        editColorCombo_->addItem(QStringLiteral("绿"), QColor(67, 160, 71));
        editColorCombo_->addItem(QStringLiteral("橙"), QColor(251, 140, 0));
        editColorCombo_->addItem(QStringLiteral("紫"), QColor(142, 36, 170));
        editColorCombo_->addItem(QStringLiteral("青"), QColor(0, 172, 193));
        editColorCombo_->addItem(QStringLiteral("金"), QColor(251, 192, 45));
        editBar->addWidget(new QLabel(QStringLiteral(" 颜色: "), this));
        editBar->addWidget(editColorCombo_);

        editSizeCombo_ = new QComboBox(this);
        editSizeCombo_->addItem(QStringLiteral("小 (8px)"), 8.0);
        editSizeCombo_->addItem(QStringLiteral("中 (12px)"), 12.0);
        editSizeCombo_->addItem(QStringLiteral("大 (16px)"), 16.0);
        editSizeCombo_->setCurrentIndex(1);
        editBar->addWidget(new QLabel(QStringLiteral(" 尺寸: "), this));
        editBar->addWidget(editSizeCombo_);
        editBar->addAction(QStringLiteral("恢复默认样式"), this, &MainWindow::onClearFeatureStyle);

        connect(editSymbolCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int) { onEditStyleChanged(); });
        connect(editColorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int) { onEditStyleChanged(); });
        connect(editSizeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int) { onEditStyleChanged(); });
    }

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

    auto* fpsCheck = new QCheckBox(QStringLiteral("帧率"), this);
    fpsCheck->setToolTip(QStringLiteral("在地图视图右上角显示当前帧率与帧率曲线"));
    fpsCheck->setChecked(mapWidget_->fpsDisplayEnabled());
    toolbar->addWidget(fpsCheck);
    connect(fpsCheck, &QCheckBox::toggled, mapWidget_, &maplite::qt::MapWidget::setFpsDisplayEnabled);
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
    connect(mapWidget_, &maplite::qt::MapWidget::featureClicked, this,
            &MainWindow::onFeatureClicked);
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
    onSymbolModeChanged(0);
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

void MainWindow::onSymbolModeChanged(int index)
{
    if (!mapWidget_ || !mapWidget_->map()) {
        return;
    }
    auto baseLayer = mapWidget_->map()->layerById(QStringLiteral("vectors"));
    auto* vectorLayer = dynamic_cast<maplite::layer::VectorLayer*>(baseLayer.get());
    if (!vectorLayer) {
        return;
    }
    const int mode = symbolCombo_ ? symbolCombo_->itemData(index).toInt() : index;
    vectorLayer->setStyleFunction({});
    vectorLayer->setMultiStyleFunction({});
    vectorLayer->setStyles({});
    switch (mode) {
    case 0:
        vectorLayer->setMultiStyleFunction(combinedSymbolStyles());
        statusLabel_->setText(QStringLiteral("要素符号：图标/星形/文字注记 + 虚线 + 纹理面"));
        break;
    case 1:
        vectorLayer->setMultiStyleFunction(geometricSymbolStyles());
        statusLabel_->setText(QStringLiteral("要素符号：规则几何符号（星形+圆点）+ 文字注记"));
        break;
    default: {
        maplite::style::Style base;
        base.fill = maplite::style::Fill{QColor(46, 160, 110, 96)};
        base.stroke = maplite::style::Stroke{QColor(24, 120, 84, 230), 2.0f};
        maplite::style::CircleStyle circle;
        circle.radius = 6.0f;
        circle.fill = maplite::style::Fill{QColor(255, 122, 48, 240)};
        circle.stroke = maplite::style::Stroke{QColor(255, 255, 255, 240), 1.5f};
        base.circle = circle;
        vectorLayer->setStyle(base);
        statusLabel_->setText(QStringLiteral("要素符号：基础点线面样式"));
        break;
    }
    }
    mapWidget_->update();
}

void MainWindow::onDrawModeChanged(int index)
{
    if (!mapWidget_ || !mapWidget_->map()) {
        return;
    }
    maplite::Map* map = mapWidget_->map();
    const auto interactions = map->interactions();
    for (const auto& interaction : interactions) {
        if (dynamic_cast<maplite::DrawInteraction*>(interaction.get())) {
            map->removeInteraction(interaction.get());
        }
    }
    const int drawType = drawCombo_ ? drawCombo_->itemData(index).toInt() : -1;
    if (drawType < 0) {
        mapWidget_->unsetCursor();
        if (statusLabel_) {
            statusLabel_->setText(QStringLiteral("浏览模式：可拖拽平移地图"));
        }
        mapWidget_->update();
        return;
    }
    auto draw = std::make_shared<maplite::DrawInteraction>(
        mapWidget_->demoVectorSource(), static_cast<maplite::DrawType>(drawType));
    const auto drawTypeEnum = static_cast<maplite::DrawType>(drawType);
    draw->setFeatureStyles(buildEditedStyleList(geometryTypeForDraw(drawTypeEnum), QString(),
                                                editSymbolIndex(), editColor(), editSize()));
    map->addInteraction(draw);
    connect(draw.get(), &maplite::DrawInteraction::drawEnd, this,
            [this](std::shared_ptr<maplite::Feature> feature) {
                if (feature) {
                    feature->properties().insert(QStringLiteral("name"),
                                                 QStringLiteral("绘制 %1").arg(++drawCounter_));
                    const maplite::GeometryType gt = feature->geometry()
                        ? feature->geometry()->type()
                        : maplite::GeometryType::Point;
                    if (mapWidget_->demoVectorSource()) {
                        mapWidget_->demoVectorSource()->setFeatureStyles(
                            feature->id(),
                            buildEditedStyleList(gt, feature->property(QStringLiteral("name")).toString(),
                                                 editSymbolIndex(), editColor(), editSize()));
                    }
                    selectedFeature_ = feature;
                    if (selectedFeatureLabel_) {
                        selectedFeatureLabel_->setText(
                            QStringLiteral("选中: %1").arg(feature->property(QStringLiteral("name")).toString()));
                    }
                }
                mapWidget_->update();
            });
    connect(draw.get(), &maplite::DrawInteraction::drawAbort, this, [this]() {
        mapWidget_->update();
        if (statusLabel_) {
            statusLabel_->setText(QStringLiteral("已取消当前绘制"));
        }
    });
    mapWidget_->setCursor(Qt::CrossCursor);
    if (statusLabel_) {
        statusLabel_->setText(QStringLiteral("绘制模式：左键加顶点，双击/回车完成，Esc 取消"));
    }
    mapWidget_->setFocus();
    mapWidget_->update();
}

int MainWindow::editSymbolIndex() const
{
    return editSymbolCombo_ ? editSymbolCombo_->currentIndex() : 0;
}

QColor MainWindow::editColor() const
{
    return editColorCombo_ ? editColorCombo_->currentData().value<QColor>()
                           : QColor(229, 57, 53);
}

float MainWindow::editSize() const
{
    return editSizeCombo_ ? editSizeCombo_->currentData().toFloat() : 12.0f;
}

void MainWindow::onFeatureClicked(const QString& id)
{
    if (!mapWidget_ || !mapWidget_->demoVectorSource()) {
        return;
    }
    const auto feature = mapWidget_->demoVectorSource()->featureById(id);
    if (!feature) {
        return;
    }
    selectedFeature_ = feature;
    const QString name = feature->property(QStringLiteral("name")).toString();
    if (selectedFeatureLabel_) {
        selectedFeatureLabel_->setText(QStringLiteral("选中: %1").arg(name.isEmpty() ? id : name));
    }
    if (statusLabel_) {
        statusLabel_->setText(QStringLiteral("已选中要素 %1，可在「要素符号编辑」工具栏修改符号样式").arg(id));
    }
    mapWidget_->update();
}

void MainWindow::onEditStyleChanged()
{
    if (!mapWidget_) {
        return;
    }
    if (selectedFeature_ && mapWidget_->demoVectorSource()) {
        const QString id = selectedFeature_->id();
        const maplite::GeometryType gt = selectedFeature_->geometry()
            ? selectedFeature_->geometry()->type()
            : maplite::GeometryType::Point;
        const QString name = selectedFeature_->property(QStringLiteral("name")).toString();
        mapWidget_->demoVectorSource()->setFeatureStyles(
            id, buildEditedStyleList(gt, name, editSymbolIndex(), editColor(), editSize()));
        if (statusLabel_) {
            statusLabel_->setText(QStringLiteral("已修改要素 %1 的符号样式").arg(id));
        }
    }
    if (mapWidget_->map()) {
        for (const auto& interaction : mapWidget_->map()->interactions()) {
            auto* draw = dynamic_cast<maplite::DrawInteraction*>(interaction.get());
            if (!draw) {
                continue;
            }
            draw->setFeatureStyles(buildEditedStyleList(
                geometryTypeForDraw(draw->drawType()), QString(), editSymbolIndex(), editColor(),
                editSize()));
        }
    }
    mapWidget_->update();
}

void MainWindow::onClearFeatureStyle()
{
    if (!mapWidget_ || !selectedFeature_ || !mapWidget_->demoVectorSource()) {
        if (statusLabel_) {
            statusLabel_->setText(QStringLiteral("请先点击选择一个要素"));
        }
        return;
    }
    const QString id = selectedFeature_->id();
    mapWidget_->demoVectorSource()->clearFeatureStyle(id);
    if (statusLabel_) {
        statusLabel_->setText(QStringLiteral("已恢复要素 %1 的图层默认样式").arg(id));
    }
    mapWidget_->update();
}
