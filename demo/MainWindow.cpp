#include "MainWindow.h"

#include "maplite/core/View.h"
#include <QStandardPaths>
#include <QRandomGenerator>
#include "maplite/core/TileGrid.h"
#include "maplite/style/RichText.h"
#include "maplite/style/RasterStyle.h"
#include "maplite/source/ZarrArray.h"
#include "maplite/source/ServiceParsers.h"
#include "maplite/source/ImageryServices.h"
#include "maplite/source/CanvasTileSource.h"
#include "maplite/layer/GpuPointLayer.h"
#include "maplite/layer/WindFieldLayer.h"
#include "maplite/layer/HeatmapLayer.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/interaction/FeatureAnimation.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/MapWidget.h"
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/XYZTileSource.h"
#include <cstring>
#include <QPixmap>
#include <QTemporaryDir>
#include "maplite/source/TileWMTSSource.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/ClusterSource.h"
#include "maplite/style/StyleExpression.h"
#include "maplite/geom/GeometryOps.h"
#include "maplite/format/VectorFormats.h"
#include "maplite/core/Projection.h"
#include "maplite/feature/Feature.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/source/ProceduralTileGenerator.h"
#include "maplite/source/VectorTileSource.h"
#include "maplite/source/TileSource.h"
#include "maplite/source/Tiles3D/Tile3DSource.h"
#include "maplite/source/Tiles3D/Tileset.h"
#include "maplite/qt/MapControls.h"
#include "maplite/qt/MapSyncGroup.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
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
#include <QVBoxLayout>
#include <QDir>
#include <QDateTime>
#include <QBuffer>
#include <QTimer>
#include <QPushButton>
#include <QMenuBar>
#include <QMenu>
#include <QClipboard>
#include <QApplication>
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
    toolbar->addAction(QStringLiteral("加载3D Tiles"), this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("选择 tileset.json"),
            QStringLiteral(MLQT_ASSETS_DIR "/tiles3d/demo"),
            QStringLiteral("3D Tiles (tileset.json *.json);;All (*)"));
        if (!path.isEmpty()) {
            mapWidget_->load3DTiles(path);
        }
    });
    toolbar->addAction(QStringLiteral("在线3D Tiles"), this, [this]() {
        // Free public sample service (Cesium Sandcastle sample data, no token required).
        mapWidget_->setVerticalExaggeration(1.0);
        mapWidget_->setOnlineTerrainEnabled(false);
        mapWidget_->setViewMode(maplite::ViewMode::Mode2D);
        mapWidget_->flyTo(-75.6121, 40.0425, 17.0, 45.0);
        mapWidget_->setPitchDeg(50.0);
        mapWidget_->load3DTiles(QStringLiteral(
            "https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json"));
    });
    toolbar->addAction(QStringLiteral("3D Tiles URL..."), this, [this]() {
        bool ok = false;
        const QString url = QInputDialog::getText(
            this, QStringLiteral("加载 3D Tiles"), QStringLiteral("tileset.json URL:"),
            QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || url.isEmpty()) {
            return;
        }
        // Headers can be supplied via MLQT_TILES3D_HEADERS (newline separated
        // "Name: Value") or entered in the dialog.
        QString headerText = qEnvironmentVariable("MLQT_TILES3D_HEADERS");
        if (headerText.trimmed().isEmpty()) {
            headerText = QInputDialog::getMultiLineText(
                this, QStringLiteral("3D Tiles 请求头"),
                QStringLiteral("每行一个 Name: Value（可留空）:"), QString(), &ok);
            if (!ok) {
                return;
            }
        }
        QHash<QString, QString> headers;
        for (const QString& rawLine : headerText.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const int colon = rawLine.indexOf(QLatin1Char(':'));
            if (colon > 0) {
                headers.insert(rawLine.left(colon).trimmed(), rawLine.mid(colon + 1).trimmed());
            }
        }
        mapWidget_->setVerticalExaggeration(1.0);
        mapWidget_->setOnlineTerrainEnabled(false);
        mapWidget_->setViewMode(maplite::ViewMode::Mode2D);
        mapWidget_->load3DTiles(url, qQNaN(), qQNaN(), headers);
        // Fly to the tileset root center once loaded.
        auto* poll = new QTimer(this);
        poll->setInterval(100);
        connect(poll, &QTimer::timeout, this, [this, poll]() {
            auto* src = mapWidget_->tile3DSource();
            if (!src) {
                return;
            }
            if (src->isLoaded() && src->tileset()) {
                double lon = 0.0, lat = 0.0, h = 0.0;
                if (maplite::source::tilesetRootCenterWgs84(*src->tileset(), lon, lat, h)) {
                    mapWidget_->flyTo(lon, lat, 17.0, 45.0);
                    mapWidget_->setPitchDeg(50.0);
                }
                poll->stop();
                poll->deleteLater();
            } else if (!src->isLoading() && !src->lastError().isEmpty()) {
                poll->stop();
                poll->deleteLater();
            }
        });
        poll->start();
    });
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
    connect(mapWidget_, &maplite::qt::MapWidget::tiles3DLoaded, this,
            [this](const QString& url, int tileCount) {
                statusLabel_->setText(
                    QStringLiteral("3D Tiles 已加载: %1 (%2 个瓦片节点)").arg(url).arg(tileCount));
                layerModel_->refresh();
            });
    connect(mapWidget_, &maplite::qt::MapWidget::tiles3DLoadFailed, this,
            [this](const QString& error) {
                statusLabel_->setText(QStringLiteral("3D Tiles 加载失败: %1").arg(error));
            });
    connect(mapWidget_, &maplite::qt::MapWidget::tiles3DClicked, this,
            [this](const QString& layerId, const QString& tileId, double lon, double lat,
                   double elev) {
                statusLabel_->setText(QStringLiteral("3D Tiles 拾取: %1/%2  Lon %3 Lat %4 H %5")
                                          .arg(layerId, tileId)
                                          .arg(lon, 0, 'f', 6)
                                          .arg(lat, 0, 'f', 6)
                                          .arg(elev, 0, 'f', 1));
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
    // ---- SDK 能力示例菜单（对应 docs/OPENLAYERS_GAP_REQUIREMENTS.md）--------
    {
        QMenu* ex = menuBar()->addMenu(QStringLiteral("示例（SDK 能力）"));

        // REQ-SRC-01 数据源加载生命周期/进度/自定义加载函数
        ex->addAction(QStringLiteral("SRC-01 自定义瓦片加载与进度"), this, [this]() {
            auto* map = mapWidget_->map();
            if (auto existing = map->layerById(QStringLiteral("basemap"))) {
                if (auto tl = std::dynamic_pointer_cast<maplite::layer::TileLayer>(existing)) {
                    auto* src = dynamic_cast<maplite::source::XYZTileSource*>(tl->tileSource());
                    if (src) {
                        src->setTileLoadFunction([this](const maplite::TileCoord& coord,
                                                        const QString&,
                                                        maplite::source::TileLoadCallback cb) {
                            QTimer::singleShot(35, this, [coord, cb]() {
                                QImage img = maplite::source::ProceduralTileGenerator::generate(
                                    coord, 256, 1.0);
                                QByteArray bytes;
                                QBuffer buf(&bytes);
                                buf.open(QIODevice::WriteOnly);
                                img.save(&buf, "PNG");
                                cb(bytes, QString());
                            });
                        });
                        connect(src, &maplite::source::TileSource::loadStarted, this, [this]() {
                            statusLabel_->setText(QStringLiteral("SRC-01: 开始加载瓦片…"));
                        }, Qt::UniqueConnection);
                        connect(src, &maplite::source::TileSource::loadProgress, this,
                                [this](int loaded, int total) {
                                    statusLabel_->setText(
                                        QStringLiteral("SRC-01 加载进度: %1 / %2").arg(loaded).arg(total));
                                }, Qt::UniqueConnection);
                        connect(src, &maplite::source::TileSource::loadEnded, this, [this]() {
                            statusLabel_->setText(QStringLiteral("SRC-01: 本批瓦片加载完成"));
                        }, Qt::UniqueConnection);
                        src->setUrlTemplate(QStringLiteral("custom://example/{z}/{x}/{y}.png"));
                        src->setOfflineMode(false);
                        src->setMemoryCacheCapacity(64);
                        statusLabel_->setText(QStringLiteral("SRC-01: 已安装自定义瓦片加载函数，等待重绘触发加载"));
                        mapWidget_->update();
                    }
                }
            }
        });

        // REQ-LAYER-01 多瓦片图层叠加
        ex->addAction(QStringLiteral("LAYER-01 多瓦片图层叠加（半透明）"), this, [this]() {
            auto map = mapWidget_->map();
            map->removeLayer(QStringLiteral("example-overlay"));
            auto* src = new maplite::source::XYZTileSource(mapWidget_);
            src->setUrlTemplate(QStringLiteral("custom://overlay/{z}/{x}/{y}.png"));
            src->setTileLoadFunction([](const maplite::TileCoord& coord, const QString&,
                                        maplite::source::TileLoadCallback cb) {
                QImage img(256, 256, QImage::Format_RGBA8888_Premultiplied);
                img.fill(QColor(255, 140, 0, 90));
                QPainter p(&img);
                p.setPen(QPen(QColor(255, 255, 255, 200), 3));
                p.drawRect(4, 4, 248, 248);
                p.setPen(QColor(255, 255, 255, 230));
                p.drawText(QRect(0, 0, 256, 256), Qt::AlignCenter,
                           QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y));
                p.end();
                QByteArray bytes;
                QBuffer buf(&bytes);
                buf.open(QIODevice::WriteOnly);
                img.save(&buf, "PNG");
                cb(bytes, QString());
            });
            auto layer = std::make_shared<maplite::layer::TileLayer>();
            layer->setId(QStringLiteral("example-overlay"));
            layer->setName(QStringLiteral("示例叠加瓦片层"));
            layer->setTileSource(src);
            layer->setOpacity(0.55);
            layer->setZIndex(1);
            map->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("LAYER-01: 已添加半透明叠加瓦片图层（透明度 0.55）"));
        });

        // REQ-LAYER-06 矢量瓦片图层（自定义加载 + 样式渲染 + 属性查询）
        ex->addAction(QStringLiteral("LAYER-06 矢量瓦片图层示例"), this, [this]() {
            auto map = mapWidget_->map();
            map->removeLayer(QStringLiteral("example-vt"));
            auto* src = new maplite::source::VectorTileSource(mapWidget_);
            src->setDiskCacheEnabled(false);
            src->setUrlTemplate(QStringLiteral("custom://vt/{z}/{x}/{y}.pbf"));
            src->setTileLoadFunction([](const maplite::TileCoord& coord, const QString&,
                                        maplite::source::TileLoadCallback cb) {
                Q_UNUSED(coord);
                maplite::format::MvtLayer ml;
                ml.name = QStringLiteral("demo");
                ml.extent = 4096;
                auto pt = std::make_shared<maplite::Feature>(
                    QStringLiteral("center"),
                    std::make_shared<maplite::geom::Point>(maplite::Coordinate(2048, 2048)));
                pt->properties().insert(QStringLiteral("name"), QStringLiteral("示例矢量瓦片点"));
                QVector<maplite::Coordinate> ring = {
                    maplite::Coordinate(600, 600), maplite::Coordinate(3400, 600),
                    maplite::Coordinate(3400, 3400), maplite::Coordinate(600, 3400),
                    maplite::Coordinate(600, 600)};
                auto poly = std::make_shared<maplite::Feature>(
                    QStringLiteral("area"),
                    std::make_shared<maplite::geom::Polygon>(
                        QVector<QVector<maplite::Coordinate>>{ring}));
                poly->properties().insert(QStringLiteral("name"), QStringLiteral("示例矢量瓦片面"));
                ml.features = {poly, pt};
                maplite::format::MvtTile tile;
                tile.layers = {ml};
                maplite::format::MvtFormat fmt;
                cb(fmt.writeTile(tile, false), QString());
            });
            auto layer = std::make_shared<maplite::layer::VectorTileLayer>();
            layer->setId(QStringLiteral("example-vt"));
            layer->setName(QStringLiteral("示例矢量瓦片图层"));
            layer->setSource(src);
            layer->setZIndex(12);
            maplite::style::Style st;
            st.fill->color = QColor(30, 136, 229, 70);
            st.stroke->color = QColor(21, 101, 192, 235);
            st.stroke->width = 2.0f;
            maplite::style::CircleStyle dot;
            dot.radius = 7.0f;
            dot.fill.color = QColor(255, 87, 34, 255);
            dot.stroke.color = QColor(255, 255, 255, 255);
            dot.stroke.width = 1.5f;
            st.circle = dot;
            layer->setStyle(st);
            map->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("LAYER-06: 矢量瓦片图层已添加（MVT 加载/样式渲染/可点击查询）"));
            mapWidget_->update();
        });

        // REQ-UI-01 控件宿主、缩放滑块、比例尺
        ex->addAction(QStringLiteral("UI-01 控件宿主与缩放滑块"), this, [this]() {
            if (!mapWidget_->zoomSliderWidget()) {
                mapWidget_->addZoomSliderControl(maplite::ControlPosition::BottomRight,
                                                 Qt::Horizontal, true);
            }
            if (!mapWidget_->scaleLineWidget()) {
                mapWidget_->setScaleLineEnabled(true);
            }
            if (!mapWidget_->controlWidget(QStringLiteral("example-btn"))) {
                auto* btn = new QPushButton(QStringLiteral("示例按钮"), mapWidget_);
                btn->setToolTip(QStringLiteral("自定义控件示例"));
                mapWidget_->addControlWidget(btn, maplite::ControlPosition::TopRight,
                                             QStringLiteral("example-btn"));
            }
            statusLabel_->setText(QStringLiteral("UI-01: 已显示缩放滑块、比例尺与自定义按钮控件"));
        });

        // REQ-VIEW-01 视图动画（分段飞行）
        ex->addAction(QStringLiteral("VIEW-01 视图动画（分段漫游）"), this, [this]() {
            maplite::View* view = mapWidget_->map()->view();
            view->setMode(maplite::ViewMode::Mode2D);
            maplite::View::AnimationOptions a;
            a.center = maplite::proj::fromLonLat(116.3974, 39.9093);
            a.zoom = 10.0;
            a.durationMs = 900;
            maplite::View::AnimationOptions b;
            b.center = maplite::proj::fromLonLat(121.4737, 31.2304);
            b.zoom = 11.0;
            b.rotationRad = 0.25;
            b.durationMs = 1100;
            view->animateSequence({a, b});
            statusLabel_->setText(QStringLiteral("VIEW-01: 分段视图动画进行中（北京 → 上海）"));
        });

        // REQ-VIEW-02 视图内边距
        ex->addAction(QStringLiteral("VIEW-02 切换视图内边距"), this, [this]() {
            maplite::View* view = mapWidget_->map()->view();
            if (view->hasPadding()) {
                view->clearPadding();
                statusLabel_->setText(QStringLiteral("VIEW-02: 已清除视图内边距"));
            } else {
                view->setPadding(24.0, 180.0, 48.0, 24.0);
                statusLabel_->setText(QStringLiteral("VIEW-02: 已设置内边距 top24/right180/bottom48/left24"));
            }
            mapWidget_->update();
        });

        // REQ-EXP-01 导出图片 / PDF / 按比例尺
        ex->addAction(QStringLiteral("EXP-01 导出图片/PDF与按比例尺出图"), this, [this]() {
            const QString base = QDir(QDir::tempPath()).filePath(
                QStringLiteral("maplite_demo_%1")
                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("HHmmss"))));
            const QString png = base + QStringLiteral(".png");
            const QString pdf = base + QStringLiteral(".pdf");
            const bool okPng = mapWidget_->exportImage(png, QSize(), 2.0, false);
            const bool okPdf = mapWidget_->exportPdf(pdf, QSizeF(210.0, 297.0));
            statusLabel_->setText(QStringLiteral("EXP-01: PNG(%1) %2 ; PDF(%3) %4")
                                      .arg(okPng ? QStringLiteral("成功") : QStringLiteral("失败"), png,
                                           okPdf ? QStringLiteral("成功") : QStringLiteral("失败"), pdf));
        });

        // REQ-EXP-02 状态链接与视角书签
        ex->addAction(QStringLiteral("EXP-02 保存视角书签"), this, [this]() {
            const bool ok = mapWidget_->addBookmark(QStringLiteral("示例书签"));
            statusLabel_->setText(ok ? QStringLiteral("EXP-02: 已保存视角书签「示例书签」")
                                     : QStringLiteral("EXP-02: 书签保存失败"));
        });
        ex->addAction(QStringLiteral("EXP-02 恢复视角书签"), this, [this]() {
            const bool ok = mapWidget_->gotoBookmark(QStringLiteral("示例书签"));
            statusLabel_->setText(ok ? QStringLiteral("EXP-02: 已恢复视角书签")
                                     : QStringLiteral("EXP-02: 未找到视角书签"));
        });
        ex->addAction(QStringLiteral("EXP-02 复制视图状态链接"), this, [this]() {
            const QString q = mapWidget_->stateToUrlQuery();
            QApplication::clipboard()->setText(QStringLiteral("?") + q);
            statusLabel_->setText(QStringLiteral("EXP-02: 已复制视图链接到剪贴板"));
        });
    }

    {
        QMenu* ex2 = menuBar()->addMenu(QStringLiteral("更多示例（SDK 能力 2）"));
        auto removeInteractions = [this](int kind) {
            const auto interactions = mapWidget_->map()->interactions();
            for (const auto& it : interactions) {
                if (!it) continue;
                const bool isMeasure = dynamic_cast<maplite::MeasureInteraction*>(it.get()) != nullptr;
                const bool isHover = dynamic_cast<maplite::HoverInteraction*>(it.get()) != nullptr;
                const bool isBox = dynamic_cast<maplite::BoxSelectInteraction*>(it.get()) != nullptr;
                const bool isSelect = dynamic_cast<maplite::SelectInteraction*>(it.get()) != nullptr;
                const bool isModify = dynamic_cast<maplite::ModifyInteraction*>(it.get()) != nullptr;
                const bool isTranslate = dynamic_cast<maplite::TranslateInteraction*>(it.get()) != nullptr;
                const int k = isMeasure ? 1 : isHover ? 2 : isBox ? 3 : isSelect ? 4 : isModify ? 5 : isTranslate ? 6 : 0;
                if (k == kind) {
                    mapWidget_->map()->removeInteraction(it.get());
                }
            }
        };

        ex2->addAction(QStringLiteral("SRC-02 WMS 图层（GetMap URL）"), this, [this]() {
            const QString id = mapWidget_->addWmsLayer(
                QStringLiteral("https://ows.terrestris.de/osm/service"),
                {{QStringLiteral("LAYERS"), QStringLiteral("OSM-WMS")},
                 {QStringLiteral("STYLES"), QString()},
                 {QStringLiteral("FORMAT"), QStringLiteral("image/png")},
                 {QStringLiteral("VERSION"), QStringLiteral("1.3.0")}},
                1.0, QStringLiteral("example-wms"));
            layerModel_->refresh();
            statusLabel_->setText(id.isEmpty() ? QStringLiteral("SRC-02: WMS 图层添加失败")
                                               : QStringLiteral("SRC-02: 已添加 WMS 图层（在线示例服务）"));
        });

        ex2->addAction(QStringLiteral("RAS-01 影像图层（整幅配准与重投影）"), this, [this]() {
            QImage img(128, 128, QImage::Format_ARGB32);
            for (int y = 0; y < 128; ++y) {
                for (int x = 0; x < 128; ++x) {
                    img.setPixelColor(x, y, QColor(x * 2, y * 2, 180, 170));
                }
            }
            const double lon = mapWidget_->centerLon();
            const double lat = mapWidget_->centerLat();
            const maplite::Extent wgs(maplite::Extent::world4326());
            const maplite::Extent ext(lon - 0.05, lat - 0.04, lon + 0.05, lat + 0.04);
            Q_UNUSED(wgs);
            const QString id = mapWidget_->addImageLayer(
                img, ext, QStringLiteral("EPSG:4326"), 0.85, QStringLiteral("example-image"));
            layerModel_->refresh();
            statusLabel_->setText(id.isEmpty() ? QStringLiteral("RAS-01: 影像图层添加失败")
                                               : QStringLiteral("RAS-01: 已添加 EPSG:4326 整幅影像图层（自动重投影）"));
        });

        ex2->addAction(QStringLiteral("DATA-01 矢量格式解析（KML/GPX/IGC/OSM/WKB）"), this, [this]() {
            using namespace maplite;
            format::VectorReadOptions opt;
            opt.featureProjection = mapWidget_->map()->view()->projectionCode();
            QVector<std::shared_ptr<Feature>> all;
            const QString kml = QStringLiteral(
                "<kml><Placemark><name>KML点</name><Point><coordinates>116.38,39.92</coordinates></Point></Placemark></kml>");
            all += format::KmlFormat().readFeatures(kml.toUtf8(), opt);
            const QString gpx = QStringLiteral(
                "<gpx><wpt lat=\"39.93\" lon=\"116.40\"><name>GPX点</name></wpt><trk><name>GPX轨迹</name><trkseg>"
                "<trkpt lat=\"39.90\" lon=\"116.40\"/><trkpt lat=\"39.95\" lon=\"116.42\"/></trkseg></trk></gpx>");
            all += format::GpxFormat().readFeatures(gpx.toUtf8(), opt);
            const QString igc = QStringLiteral(
                "HFPLTPILOT:Demo\r\nB1200004000000N11600000EA0100001000\r\nB1201004010000N11601000EA0110001100\r\n");
            all += format::IgcFormat().readFeatures(igc.toUtf8(), opt);
            const QString topo = QStringLiteral(
                "{\"type\":\"Topology\",\"transform\":{\"scale\":[1,1],\"translate\":[0,0]},"
                "\"arcs\":[[[0,0],[10,10],[-5,5]]],\"objects\":{\"l\":{\"type\":\"LineString\",\"arcs\":[0],\"properties\":{\"name\":\"Topo线\"}}}}");
            all += format::TopoJsonFormat().readFeatures(topo.toUtf8(), opt);
            for (const auto& f : all) {
                if (f) f->properties().insert(QStringLiteral("example"), QStringLiteral("DATA-01"));
            }
            mapWidget_->demoVectorSource()->addFeatures(all);
            statusLabel_->setText(QStringLiteral("DATA-01: 已解析 KML/GPX/IGC/TopoJSON 示例要素 %1 条")
                                      .arg(all.size()));
        });

        ex2->addAction(QStringLiteral("DATA-02 几何运算（缓冲/平滑/经纬网格）"), this, [this]() {
            using namespace maplite;
            const QString projCode = mapWidget_->map()->view()->projectionCode();
            const double lon = mapWidget_->centerLon();
            const double lat = mapWidget_->centerLat();
            const Coordinate c = proj::fromLonLat(lon, lat);
            QVector<std::shared_ptr<Feature>> feats;
            auto buf = geom::ops::buffer(geom::Point(c), mapWidget_->map()->view()->resolution() * 60.0, 36);
            if (buf) {
                auto f = std::make_shared<Feature>(QStringLiteral("example-buffer"), buf);
                f->properties().insert(QStringLiteral("name"), QStringLiteral("缓冲示例"));
                feats.append(f);
            }
            const auto grid = geom::ops::graticule(lon - 0.2, lat - 0.15, lon + 0.2, lat + 0.15, 0.05, projCode);
            for (const auto& f : grid) {
                if (f) feats.append(f);
            }
            for (const auto& f : feats) {
                if (f) f->properties().insert(QStringLiteral("example"), QStringLiteral("DATA-02"));
            }
            mapWidget_->demoVectorSource()->addFeatures(feats);
            statusLabel_->setText(QStringLiteral("DATA-02: 已添加点缓冲与经纬网格要素 %1 条").arg(feats.size()));
        });

        ex2->addAction(QStringLiteral("STYLE-01 样式表达式与属性过滤"), this, [this]() {
            using namespace maplite;
            auto layer = std::dynamic_pointer_cast<layer::VectorLayer>(
                mapWidget_->map()->layerById(QStringLiteral("vectors")));
            if (!layer) return;
            QJsonParseError pe;
            const QJsonArray filter = QJsonDocument::fromJson(
                QByteArrayLiteral(R"(["!=",["get","example"],"hidden"])")).array();
            layer->setFilter(style::StyleExpression::makeFilter(QJsonValue(filter)));
            QJsonObject obj;
            obj.insert(QStringLiteral("circle"),
                       QJsonObject{{QStringLiteral("radius"),
                                    QJsonValue(QJsonArray{QStringLiteral("+"), 4.0,
                                                          QJsonValue(QJsonArray{QStringLiteral("get"), QStringLiteral("weight")})})},
                                   {QStringLiteral("color"), QJsonValue(QJsonArray{QStringLiteral("get"), QStringLiteral("color")})}});
            layer->setStyleFunction(style::StyleExpression::makeStyleFunction(obj));
            statusLabel_->setText(QStringLiteral("STYLE-01: 已应用表达式样式函数与过滤（示例要素可见）"));
            mapWidget_->update();
        });

        ex2->addAction(QStringLiteral("STYLE-02 渐变填充与图标滤镜示例"), this, [this]() {
            using namespace maplite;
            auto layer = std::dynamic_pointer_cast<layer::VectorLayer>(
                mapWidget_->map()->layerById(QStringLiteral("vectors")));
            if (!layer) return;
            layer->setFilter({});
            style::Style s;
            style::Fill grad;
            grad.gradientStops = {{0.0, QColor(255, 99, 71, 150)}, {1.0, QColor(30, 144, 255, 150)}};
            grad.gradientType = style::Fill::GradientType::Linear;
            grad.gradientStart = QPointF(0, 0);
            grad.gradientEnd = QPointF(1, 1);
            s.fill = grad;
            s.stroke = style::Stroke{QColor(60, 60, 120, 230), 2.0f};
            style::CircleStyle circle;
            circle.radius = 7.0f;
            circle.fill.color = QColor(255, 255, 255, 255);
            circle.stroke.color = QColor(255, 152, 0, 255);
            s.circle = circle;
            layer->setMultiStyleFunction({});
            layer->setStyleFunction({});
            layer->setStyle(s);
            statusLabel_->setText(QStringLiteral("STYLE-02: 已应用线性渐变面填充样式"));
            mapWidget_->update();
        });

        ex2->addAction(QStringLiteral("STYLE-05 自定义要素渲染回调"), this, [this]() {
            using namespace maplite;
            auto layer = std::dynamic_pointer_cast<layer::VectorLayer>(
                mapWidget_->map()->layerById(QStringLiteral("vectors")));
            if (!layer) return;
            layer->setCustomFeatureRenderer(
                [](QPainter& p, const Feature& f, const render::VectorStyleRenderContext& ctx, double) {
                    Q_UNUSED(f);
                    const Coordinate center = ctx.origin;
                    QPointF pt;
                    if (render::VectorStyleRenderer::projectPoint(center, ctx.origin, ctx.mvp,
                                                                   ctx.viewport, &pt)) {
                        p.setPen(QPen(QColor(0, 188, 212), 2.0));
                        p.setBrush(Qt::NoBrush);
                        p.drawEllipse(pt, 18.0, 18.0);
                        p.drawLine(pt + QPointF(-24, 0), pt + QPointF(24, 0));
                        p.drawLine(pt + QPointF(0, -24), pt + QPointF(0, 24));
                    }
                });
            statusLabel_->setText(QStringLiteral("STYLE-05: 已设置自定义要素渲染回调（中心十字圆圈）"));
            mapWidget_->update();
        });

        ex2->addAction(QStringLiteral("INT-05 测量交互（距离）"), this, [this, removeInteractions]() {
            removeInteractions(1);
            auto measure = std::make_shared<maplite::MeasureInteraction>();
            measure->setMode(maplite::MeasureMode::Distance);
            measure->setGeodesic(true);
            measure->setTargetSource(mapWidget_->demoVectorSource());
            mapWidget_->map()->addInteraction(measure);
            statusLabel_->setText(QStringLiteral("INT-05: 单击地图加点测距，双击或回车完成，Esc 取消"));
        });
        ex2->addAction(QStringLiteral("INT-05 测量交互（面积）"), this, [this, removeInteractions]() {
            removeInteractions(1);
            auto measure = std::make_shared<maplite::MeasureInteraction>();
            measure->setMode(maplite::MeasureMode::Area);
            measure->setGeodesic(true);
            measure->setTargetSource(mapWidget_->demoVectorSource());
            mapWidget_->map()->addInteraction(measure);
            statusLabel_->setText(QStringLiteral("INT-05: 单击地图加点测面积，双击或回车完成，Esc 取消"));
        });

        ex2->addAction(QStringLiteral("INT-01 选择/悬停/框选示例"), this, [this, removeInteractions]() {
            using namespace maplite;
            removeInteractions(2); removeInteractions(3); removeInteractions(4);
            auto select = std::make_shared<SelectInteraction>();
            select->setTolerancePx(8.0);
            mapWidget_->map()->addInteraction(select);
            auto hover = std::make_shared<HoverInteraction>();
            hover->setTolerancePx(8.0);
            mapWidget_->map()->addInteraction(hover);
            auto box = std::make_shared<BoxSelectInteraction>();
            mapWidget_->map()->addInteraction(box);
            statusLabel_->setText(QStringLiteral("INT-01: 单击/Shift 加选/Ctrl 切换选择，悬停检测，拖拽框选"));
            mapWidget_->update();
        });

        ex2->addAction(QStringLiteral("INT-02 编辑交互（顶点修改/平移/吸附）"), this, [this, removeInteractions]() {
            using namespace maplite;
            removeInteractions(5); removeInteractions(6);
            auto modify = std::make_shared<ModifyInteraction>(mapWidget_->demoVectorSource());
            modify->setTolerancePx(10.0);
            modify->setSnapSource(mapWidget_->demoVectorSource());
            modify->setSnapTolerancePx(10.0);
            mapWidget_->map()->addInteraction(modify);
            auto translate = std::make_shared<TranslateInteraction>(mapWidget_->demoVectorSource());
            translate->setTolerancePx(10.0);
            mapWidget_->map()->addInteraction(translate);
            statusLabel_->setText(QStringLiteral("INT-02: 拖拽要素顶点修改（开启吸附）；先点空白处再拖要素平移"));
        });

        ex2->addAction(QStringLiteral("UI-02 内置控件集（旋转/坐标/版权/图例/鹰眼/全屏）"), this, [this]() {
            if (!mapWidget_->controlWidget(QStringLiteral("rotate-control")))
                mapWidget_->addRotateControl();
            if (!mapWidget_->controlWidget(QStringLiteral("mouse-position-control")))
                mapWidget_->addMousePositionControl();
            if (!mapWidget_->controlWidget(QStringLiteral("attribution-control"))) {
                auto* attr = mapWidget_->addAttributionControl();
                if (attr) {
                    attr->addAttribution(QStringLiteral("示例数据 © MapLiteQt"));
                    attr->setAutoCollapse(true);
                }
            }
            if (!mapWidget_->controlWidget(QStringLiteral("overview-map-control")))
                mapWidget_->addOverviewMapControl(maplite::ControlPosition::TopLeft);
            if (!mapWidget_->controlWidget(QStringLiteral("legend-control"))) {
                auto* legend = mapWidget_->addLegendControl(maplite::ControlPosition::BottomLeft);
                if (legend) {
                    legend->setTitle(QStringLiteral("图例"));
                    legend->setEntries({{QColor(255, 99, 71), QStringLiteral("示例面")},
                                        {QColor(33, 150, 243), QStringLiteral("水系")}});
                }
            }
            if (!mapWidget_->controlWidget(QStringLiteral("fullscreen-control")))
                mapWidget_->addFullscreenControl();
            statusLabel_->setText(QStringLiteral("UI-02: 已显示旋转、鼠标坐标、版权、鹰眼、图例与全屏控件"));
        });

        ex2->addAction(QStringLiteral("UI-03 浮层宿主（弹窗/悬停提示）"), this, [this]() {
            using namespace maplite;
            const Coordinate pos = proj::fromLonLat(mapWidget_->centerLon(), mapWidget_->centerLat());
            auto* label = new QLabel(QStringLiteral("示例弹窗：地理坐标锚定浮层"), mapWidget_);
            label->setStyleSheet(QStringLiteral(
                "QLabel{background:white;border:1px solid #607d8b;border-radius:6px;padding:8px 10px;color:#263238;}"));
            label->adjustSize();
            mapWidget_->showOverlayPopup(QStringLiteral("example-popup"), label, pos,
                                         maplite::OverlayPositioning::BottomCenter,
                                         QPointF(0.0, -18.0));
            mapWidget_->showOverlayTooltip(QStringLiteral("example-tip"),
                                           QStringLiteral("悬停提示示例（3 秒后自动隐藏）"),
                                           pos, 3000);
            statusLabel_->setText(QStringLiteral("UI-03: 已显示坐标锚定弹窗与自动隐藏提示"));
        });

        ex2->addAction(QStringLiteral("VIEW-03 世界投影（Equal Earth / Mollweide）"), this, [this]() {
            maplite::View* view = mapWidget_->map()->view();
            static const QStringList codes = {
                QStringLiteral("EPSG:3857"), maplite::proj::equalEarthEpsgCode(),
                maplite::proj::mollweideCode()};
            static int idx = 0;
            idx = (idx + 1) % codes.size();
            view->setProjection(codes.at(idx));
            statusLabel_->setText(QStringLiteral("VIEW-03: 已切换投影 %1").arg(codes.at(idx)));
            mapWidget_->update();
        });

        ex2->addAction(QStringLiteral("DATA-03 要素动画（沿路径移动/逐帧）"), this, [this]() {
            using namespace maplite;
            const double lon = mapWidget_->centerLon();
            const double lat = mapWidget_->centerLat();
            const Coordinate c = proj::fromLonLat(lon, lat);
            const double dx = mapWidget_->map()->view()->resolution() * 80.0;
            auto f = std::make_shared<Feature>(QStringLiteral("example-anim"),
                                               std::make_shared<geom::Point>(c));
            f->properties().insert(QStringLiteral("name"), QStringLiteral("动画帧 0"));
            mapWidget_->demoVectorSource()->addFeature(f);
            auto anim = new FeatureAnimator(mapWidget_->demoVectorSource(),
                                            QStringLiteral("example-anim"), mapWidget_);
            anim->setPath({c, Coordinate(c.x + dx, c.y), Coordinate(c.x + dx, c.y + dx),
                           Coordinate(c.x, c.y + dx), c});
            anim->setDurationMs(6000);
            anim->setLoop(true);
            anim->setFrameCount(8);
            anim->setFrameProperty(QStringLiteral("frame"));
            anim->setUpdateCallback([](Feature& feat, double, int frame) {
                feat.properties().insert(QStringLiteral("name"),
                                         QStringLiteral("动画帧 %1").arg(frame));
            });
            connect(anim, &QObject::destroyed, this, [this]() {
                statusLabel_->setText(QStringLiteral("DATA-03: 要素动画已结束"));
            });
            // 新动画替换旧动画：移除旧源中的示例要素即可；简单起见允许多个演示要素共存。
            QTimer::singleShot(4500, anim, &QObject::deleteLater);
            anim->start();
            statusLabel_->setText(QStringLiteral("DATA-03: 已启动要素沿路径移动与逐帧动画（6 秒循环）"));
        });

        ex2->addAction(QStringLiteral("UI-04 双图联动示例"), this, [this]() {
            auto* dlg = new QDialog(this);
            dlg->setAttribute(Qt::WA_DeleteOnClose, true);
            dlg->setWindowTitle(QStringLiteral("UI-04 双图联动（同步视图）"));
            dlg->resize(520, 380);
            auto* layout = new QVBoxLayout(dlg);
            auto* second = new maplite::qt::MapWidget(dlg);
            layout->addWidget(second);
            second->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
            auto* group = new maplite::qt::MapSyncGroup(dlg);
            group->addMap(mapWidget_);
            group->addMap(second);
            dlg->show();
            statusLabel_->setText(QStringLiteral("UI-04: 已打开联动副图，拖动/缩放主图将同步副图"));
        });

        ex2->addAction(QStringLiteral("DATA-04 点聚合随视图缩放联动"), this, [this]() {
            using namespace maplite;
            mapWidget_->map()->removeLayer(QStringLiteral("example-cluster"));
            auto* cluster = new source::ClusterSource(mapWidget_);
            cluster->setSource(mapWidget_->demoVectorSource());
            cluster->setDistancePx(40.0);
            cluster->attachToView(mapWidget_->map()->view());
            auto layer = std::make_shared<layer::VectorLayer>();
            layer->setId(QStringLiteral("example-cluster"));
            layer->setName(QStringLiteral("示例点聚合"));
            layer->setSource(cluster);
            layer->setZIndex(11);
            layer->setStyleFunction([](const Feature& f, double) {
                style::Style s;
                const int count = f.property(QStringLiteral("features"), 1).toInt();
                const double radius = count > 1 ? 9.0 + std::sqrt(static_cast<double>(count)) * 4.0 : 5.0;
                style::CircleStyle circle;
                circle.radius = static_cast<float>(radius);
                circle.fill.color = count > 1 ? QColor(229, 57, 53, 220) : QColor(255, 152, 0, 230);
                circle.stroke.color = QColor(255, 255, 255, 240);
                circle.stroke.width = 2.0f;
                s.circle = circle;
                if (count > 1) {
                    style::TextStyle t;
                    t.text = QString::number(count);
                    t.fontSize = 12.0f;
                    t.bold = true;
                    t.color = Qt::white;
                    t.textAlign = style::TextAlign::Center;
                    s.text = t;
                }
                return s;
            });
            mapWidget_->map()->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("DATA-04: 已添加与 View 联动的点聚合图层（缩放自动重算）"));
            mapWidget_->update();
        });

        ex2->addAction(QStringLiteral("INT-04 定位标记与设备朝向示例"), this, [this]() {
            mapWidget_->updateGeolocation(mapWidget_->centerLon(), mapWidget_->centerLat(),
                                          15.0, 0.0, true);
            mapWidget_->setDeviceOrientation(0.0);
            statusLabel_->setText(QStringLiteral("INT-04: 已显示定位标记；支持拖放 GeoJSON/KML/GPX/IGC/OSM/WKT 文件到地图"));
        });
    }

    {
        QMenu* ex3 = menuBar()->addMenu(QStringLiteral("完整示例（SDK 能力 3）"));

        ex3->addAction(QStringLiteral("VIEW-04 自定义 512px 瓦片网格"), this, [this]() {
            using namespace maplite;
            mapWidget_->map()->removeLayer(QStringLiteral("example-grid512"));
            auto* src = new maplite::source::CanvasTileSource(mapWidget_);
            src->setTileGrid(TileGrid::createXYZ(Extent::world3857(), 10, 512));
            src->setRenderFunction([](const TileCoord& c, int size) {
                QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
                img.fill(QColor(20, 60, 90, 120));
                QPainter p(&img);
                p.setPen(QPen(QColor(255, 235, 59, 220), 2.0));
                p.drawRect(2, 2, size - 5, size - 5);
                p.setPen(Qt::white);
                p.setFont(QFont(QStringLiteral("Sans Serif"), 14, QFont::Bold));
                p.drawText(QRect(0, 0, size, size), Qt::AlignCenter,
                           QStringLiteral("512网格\n%1/%2/%3").arg(c.z).arg(c.x).arg(c.y));
                p.end();
                return img;
            });
            auto layer = std::make_shared<maplite::layer::TileLayer>();
            layer->setId(QStringLiteral("example-grid512"));
            layer->setName(QStringLiteral("512px 自定义网格"));
            layer->setTileSource(src);
            layer->setOpacity(0.85);
            layer->setZIndex(4);
            mapWidget_->map()->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("VIEW-04: 已添加 512px 自定义瓦片网格图层（缩放查看瓦片编号）"));
            mapWidget_->update();
        });

        ex3->addAction(QStringLiteral("LAYER-02 图层裁剪/卷帘/放大镜"), this, [this]() {
            using namespace maplite;
            const QString id = mapWidget_->addCanvasTileLayer(
                QStringLiteral("example-swipe"),
                [](const TileCoord& c, int size) {
                    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
                    img.fill(QColor(255, 120, 0, 110));
                    QPainter p(&img);
                    p.setPen(QColor(255, 255, 255, 180));
                    p.drawLine(0, 0, size, size);
                    p.drawLine(size, 0, 0, size);
                    p.setPen(Qt::white);
                    p.drawText(QRect(0, 0, size, size), Qt::AlignCenter,
                               QStringLiteral("卷帘层 %1/%2/%3").arg(c.z).arg(c.x).arg(c.y));
                    p.end();
                    return img;
                }, 1.0, 6);
            mapWidget_->setLayerSwipe(id, 0.5, Qt::Vertical);
            mapWidget_->setMagnifierOptions(90.0, 2.5);
            mapWidget_->setMagnifierCenter(QPointF(mapWidget_->width() * 0.5,
                                                     mapWidget_->height() * 0.5));
            mapWidget_->setMagnifierEnabled(true);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("LAYER-02: 已添加卷帘对比层（左半显示）与指针放大镜"));
        });

        ex3->addAction(QStringLiteral("LAYER-03 Canvas 瓦片/自定义图层/网格调试"), this, [this]() {
            using namespace maplite;
            const QString id = mapWidget_->addCanvasTileLayer(
                QStringLiteral("example-canvas"),
                [](const TileCoord& c, int size) {
                    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
                    img.fill(((c.x + c.y) & 1) ? QColor(0, 150, 136, 90)
                                              : QColor(0, 100, 160, 90));
                    QPainter p(&img);
                    p.setPen(QPen(QColor(255, 255, 255, 160), 1.0));
                    p.drawRect(0, 0, size - 1, size - 1);
                    p.setPen(Qt::white);
                    p.drawText(8, 18, QStringLiteral("%1/%2/%3").arg(c.z).arg(c.x).arg(c.y));
                    p.end();
                    return img;
                }, 0.9, 7);
            mapWidget_->setTileGridDebugEnabled(true);
            mapWidget_->setCustomLayerRenderer(
                QStringLiteral("example-overlay"),
                [](QPainter& p, const QSize& size, const maplite::render::MapCamera&) {
                    p.save();
                    p.setPen(QColor(255, 255, 255, 230));
                    p.setBrush(QColor(20, 30, 46, 170));
                    p.drawRoundedRect(QRectF(10, 10, 210, 30), 6, 6);
                    p.drawText(QRectF(10, 10, 210, 30), Qt::AlignCenter,
                               QStringLiteral("自定义图层渲染回调 / 网格调试"));
                    p.restore();
                    Q_UNUSED(size);
                });
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("LAYER-03: 已添加 Canvas 瓦片图层、网格调试与自定义图层回调"));
            mapWidget_->update();
        });

        ex3->addAction(QStringLiteral("LAYER-04 热力图图层"), this, [this]() {
            using namespace maplite;
            mapWidget_->map()->removeLayer(QStringLiteral("example-heatmap"));
            auto* src = new maplite::source::VectorSource(mapWidget_);
            const double lon0 = mapWidget_->centerLon();
            const double lat0 = mapWidget_->centerLat();
            QRandomGenerator rng(20261223u);
            for (int i = 0; i < 80; ++i) {
                const double lon = lon0 + (rng.generateDouble() - 0.5) * 0.12;
                const double lat = lat0 + (rng.generateDouble() - 0.5) * 0.09;
                auto f = std::make_shared<maplite::Feature>(
                    QStringLiteral("heat-%1").arg(i),
                    std::make_shared<maplite::geom::Point>(maplite::proj::fromLonLat(lon, lat)));
                f->properties().insert(QStringLiteral("weight"),
                                       0.5 + rng.generateDouble() * 2.5);
                src->addFeature(f);
            }
            auto layer = std::make_shared<maplite::layer::HeatmapLayer>();
            layer->setId(QStringLiteral("example-heatmap"));
            layer->setName(QStringLiteral("示例热力图"));
            layer->setSource(src);
            layer->setRadiusPx(28);
            layer->setBlur(0.55);
            layer->setWeightProperty(QStringLiteral("weight"));
            layer->setZIndex(16);
            layer->setOpacity(0.9);
            layer->setGradient({{0.0, QColor(0, 0, 255, 0)}, {0.25, QColor(0, 128, 255, 150)},
                                {0.5, QColor(0, 220, 120, 190)}, {0.75, QColor(255, 220, 0, 210)},
                                {1.0, QColor(255, 40, 0, 235)}});
            mapWidget_->map()->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("LAYER-04: 已添加带权重热力图（80 个随机点，缩放查看半径不变）"));
            mapWidget_->update();
        });

        ex3->addAction(QStringLiteral("LAYER-05 GPU 批量点图层"), this, [this]() {
            using namespace maplite;
            mapWidget_->map()->removeLayer(QStringLiteral("example-gpu-points"));
            auto layer = std::make_shared<maplite::layer::GpuPointLayer>();
            layer->setId(QStringLiteral("example-gpu-points"));
            layer->setName(QStringLiteral("GPU 批量点"));
            layer->setZIndex(17);
            layer->setOpacity(0.95);
            const Coordinate center = mapWidget_->map()->view()->center();
            const double dx = mapWidget_->map()->view()->resolution() * 30.0;
            QVector<GpuPoint> pts;
            for (int i = 0; i < 400; ++i) {
                const double a = i * 0.45;
                const double r = 1.0 + i * 0.04;
                GpuPoint p;
                p.coord = Coordinate(center.x + std::cos(a) * r * dx * 0.25,
                                     center.y + std::sin(a) * r * dx * 0.25);
                p.color = QColor::fromHsv((i * 7) % 360, 220, 240, 230);
                p.size = 6.0f + static_cast<float>(i % 5) * 2.0f;
                pts.append(p);
            }
            layer->setPoints(pts);
            mapWidget_->map()->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("LAYER-05: 已添加 400 个 GPU 批量点（GL 着色器渲染，离屏导出为 CPU 回退）"));
            mapWidget_->update();
        });

        ex3->addAction(QStringLiteral("LAYER-07 风场流线与箭头"), this, [this]() {
            using namespace maplite;
            mapWidget_->map()->removeLayer(QStringLiteral("example-wind"));
            const Coordinate c = mapWidget_->map()->view()->center();
            const double r = mapWidget_->map()->view()->resolution() * 300.0;
            const int N = 16;
            QVector<float> u(N * N), v(N * N);
            for (int y = 0; y < N; ++y) {
                for (int x = 0; x < N; ++x) {
                    const double nx = (x + 0.5) / N - 0.5;
                    const double ny = (y + 0.5) / N - 0.5;
                    // 气旋型风场 + 背景东风
                    u[y * N + x] = static_cast<float>(-ny * 12.0 + 4.0);
                    v[y * N + x] = static_cast<float>(nx * 12.0);
                }
            }
            auto layer = std::make_shared<maplite::layer::WindFieldLayer>();
            layer->setId(QStringLiteral("example-wind"));
            layer->setName(QStringLiteral("示例风场"));
            layer->setZIndex(18);
            layer->setField(N, N, u, v, Extent(c.x - r, c.y - r, c.x + r, c.y + r));
            layer->setDensity(12);
            layer->setLineLengthPx(46.0);
            layer->setArrowSizePx(8.0);
            layer->setSpeedRange(0.0, 14.0);
            layer->setColorStops({{0.0, QColor(33, 150, 243)}, {0.5, QColor(0, 200, 83)},
                                  {0.8, QColor(255, 235, 59)}, {1.0, QColor(244, 67, 54)}});
            layer->setAnimationPhase(0.0);
            mapWidget_->map()->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("LAYER-07: 已添加气旋风场图层（流线 + 箭头，按速度着色）"));
            mapWidget_->update();
        });

        ex3->addAction(QStringLiteral("SRC-03 WMTS 能力文档解析"), this, [this]() {
            using namespace maplite;
            const QByteArray xml = QByteArrayLiteral(
                "<Capabilities xmlns=\"http://www.opengis.net/wmts/1.0\" xmlns:ows=\"http://www.opengis.net/ows/1.1\" version=\"1.0.0\">"
                "<Contents><Layer><ows:Identifier>base</ows:Identifier><Format>image/png</Format>"
                "<TileMatrixSetLink><TileMatrixSet>WebMercatorQuad</TileMatrixSet></TileMatrixSetLink></Layer>"
                "<TileMatrixSet><ows:Identifier>WebMercatorQuad</ows:Identifier><ows:SupportedCRS>EPSG:3857</ows:SupportedCRS>"
                "<TileMatrix><ows:Identifier>0</ows:Identifier><ScaleDenominator>559082264.0287178</ScaleDenominator>"
                "<TopLeftCorner>-20037508.3427892 20037508.3427892</TopLeftCorner><TileWidth>256</TileWidth>"
                "<TileHeight>256</TileHeight><MatrixWidth>1</MatrixWidth><MatrixHeight>1</MatrixHeight></TileMatrix>"
                "</TileMatrixSet></Contents></Capabilities>");
            maplite::source::TileWMTSSource src;
            const bool ok = src.loadCapabilitiesXml(xml);
            const auto caps = src.capabilities();
            statusLabel_->setText(QStringLiteral("SRC-03: WMTS 解析%1，图层 %2 个，矩阵集 %3 个，矩阵 %4 个")
                                      .arg(ok ? QStringLiteral("成功") : QStringLiteral("失败"))
                                      .arg(caps.layers.size()).arg(caps.tileMatrixSetList.size())
                                      .arg(caps.tileMatrixSetList.isEmpty() ? 0 : caps.tileMatrixSetList.first().matrices.size()));
        });

        ex3->addAction(QStringLiteral("SRC-04 ArcGIS REST 瓦片图层"), this, [this]() {
            using namespace maplite;
            mapWidget_->map()->removeLayer(QStringLiteral("example-arcgis"));
            auto* src = new maplite::source::XYZTileSource(mapWidget_);
            const QString service = QStringLiteral(
                "https://server.arcgisonline.com/ArcGIS/rest/services/World_Street_Map/MapServer");
            src->setTileUrlBuilder([service](const TileCoord& coord) {
                return maplite::source::ArcGisRestSource::tileUrl(service, coord);
            });
            src->setUrlTemplate(service);
            src->setTileUrlBuilder([service](const TileCoord& coord) {
                return maplite::source::ArcGisRestSource::tileUrl(service, coord);
            });
            auto layer = std::make_shared<maplite::layer::TileLayer>();
            layer->setId(QStringLiteral("example-arcgis"));
            layer->setName(QStringLiteral("ArcGIS REST 瓦片"));
            layer->setTileSource(src);
            layer->setZIndex(5);
            layer->setOpacity(0.9);
            mapWidget_->map()->addLayer(layer);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("SRC-04: 已添加 ArcGIS REST MapServer 瓦片图层（tile/z/y/x）"));
        });

        ex3->addAction(QStringLiteral("SRC-05 TileJSON/PMTiles/IIIF/Zoomify/Bing 解析"), this, [this]() {
            using namespace maplite;
            const auto info = maplite::source::parseTileJson(QByteArrayLiteral(
                "{\"tilejson\":\"3.0.0\",\"tiles\":[\"https://tile.example/{z}/{x}/{y}.png\"],\"minzoom\":2,\"maxzoom\":14,\"scheme\":\"tms\",\"attribution\":\"© Demo\"}"));
            const maplite::source::ZoomifySource zoom(4096, 3072, 256);
            const QString iiif = maplite::source::IiifSource::tileUrl(
                QStringLiteral("https://iiif.example/iiif/2/img"), 4096, 3072,
                maplite::TileCoord{2, 1, 0}, 256);
            const QString bing = maplite::source::BingMaps::tileUrl(
                QStringLiteral("A"), 3, 5, 3, QString());
            statusLabel_->setText(QStringLiteral("SRC-05: TileJSON %1（%2 级）；Zoomify 层级 %3，URL %4；IIIF %5；Bing quadkey=%6")
                                      .arg(info.valid ? QStringLiteral("有效") : QStringLiteral("无效"))
                                      .arg(info.maxzoom).arg(zoom.zoomLevels())
                                      .arg(zoom.tileUrl(QStringLiteral("https://img.example/z"), 0, 0, 0))
                                      .arg(iiif).arg(maplite::source::BingMaps::quadkey(3, 5, 3)));
        });

        ex3->addAction(QStringLiteral("SRC-06 WFS 请求与要素解析"), this, [this]() {
            using namespace maplite;
            const Extent bbox(mapWidget_->centerLon() - 0.1, mapWidget_->centerLat() - 0.1,
                              mapWidget_->centerLon() + 0.1, mapWidget_->centerLat() + 0.1);
            const QString url = maplite::source::WfsSource::getFeatureUrl(
                QStringLiteral("https://wfs.example/ows"), QStringLiteral("demo:roads"),
                QStringLiteral("2.0.0"), &bbox, QStringLiteral("EPSG:4326"), 100, 0);
            const QByteArray geo = QByteArrayLiteral(
                "{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\","
                "\"properties\":{\"name\":\"WFS示例\"},\"geometry\":{\"type\":\"Point\","
                "\"coordinates\":[116.4,39.9]}}]}");
            auto feats = maplite::source::WfsSource::parseGeoJson(geo,
                QStringLiteral("EPSG:4326"), mapWidget_->map()->view()->projectionCode());
            mapWidget_->demoVectorSource()->addFeatures(feats);
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("SRC-06: WFS GetFeature URL 已生成（%1），解析示例要素 %2 条")
                                      .arg(url.left(48)).arg(feats.size()));
        });

        ex3->addAction(QStringLiteral("SRC-07 UTFGrid 属性查询"), this, [this]() {
            using namespace maplite;
            const auto grid = maplite::source::UtfGrid::parse(QByteArrayLiteral(
                "{\"cols\":2,\"rows\":2,\"grid\":\" ! !\",\"keys\":[\"\",\"road\"],"
                "\"data\":{\"road\":{\"name\":\"Main St\",\"lanes\":4}}}"), 256);
            const QVariantMap attr = grid.queryAtPixel(192, 32);
            statusLabel_->setText(QStringLiteral("SRC-07: UTFGrid 命中 %1，属性 name=%2 lanes=%3")
                                      .arg(attr.isEmpty() ? QStringLiteral("无") : QStringLiteral("road"))
                                      .arg(attr.value(QStringLiteral("name")).toString())
                                      .arg(attr.value(QStringLiteral("lanes")).toInt()));
        });

        ex3->addAction(QStringLiteral("RAS-04 STAC/Sentinel Hub/时序影像"), this, [this]() {
            using namespace maplite;
            const QString search = maplite::source::StacClient::searchUrl(
                QStringLiteral("https://stac.example/v1/"),
                maplite::Extent(100, 20, 110, 30),
                QStringLiteral("2026-01-01T00:00:00Z"), QStringLiteral("2026-01-31T23:59:59Z"),
                {QStringLiteral("sentinel-2-l2a")}, 5);
            const QByteArray body = maplite::source::SentinelHubClient::buildProcessBody(
                maplite::Extent(100, 20, 110, 30), 512, 512,
                QStringLiteral("//VERSION=3\nreturn [0];"),
                QStringLiteral("2026-01-01"), QStringLiteral("2026-01-31"));
            const QString dated = maplite::source::TimeSeriesImagery::datedUrl(
                QStringLiteral("https://tiles.example/{z}/{x}/{y}.png?date={date}"),
                maplite::TileCoord{2, 1, 1}, QDate(2026, 1, 15));
            statusLabel_->setText(QStringLiteral("RAS-04: STAC 搜索 URL(%1)；Sentinel 请求体 %2 字节；按日期瓦片 %3")
                                      .arg(search.left(40)).arg(body.size()).arg(dated));
        });

        ex3->addAction(QStringLiteral("RAS-05 GeoZarr 数组读取"), this, [this]() {
            using namespace maplite;
            QTemporaryDir dir;
            QDir().mkpath(dir.path());
            QFile za(dir.path() + QStringLiteral("/.zarray"));
            if (za.open(QIODevice::WriteOnly)) {
                za.write(R"({"zarr_format":2,"shape":[2,2],"chunks":[2,2],"dtype":"<f4","compressor":null,"fill_value":0,"order":"C"})");
                za.close();
            }
            QFile chunk(dir.path() + QStringLiteral("/0.0"));
            if (chunk.open(QIODevice::WriteOnly)) {
                QByteArray raw(16, '\0');
                for (int i = 0; i < 4; ++i) { const float f = static_cast<float>(i + 1); std::memcpy(raw.data() + i * 4, &f, 4); }
                chunk.write(raw);
                chunk.close();
            }
            const auto arr = maplite::source::ZarrArray::open(dir.path());
            double v = 0.0;
            arr.valueAt({1, 1}, &v);
            statusLabel_->setText(QStringLiteral("RAS-05: Zarr 2x2 读取%1，value(1,1)=%2")
                                      .arg(arr.isValid() ? QStringLiteral("成功") : QStringLiteral("失败"))
                                      .arg(v));
        });

        ex3->addAction(QStringLiteral("RAS-06 栅格运算/分形/等高线"), this, [this]() {
            using namespace maplite;
            const auto frac = maplite::style::RasterOps::fractal(32, 32, 7, 0.55, 4);
            const auto lines = maplite::style::RasterOps::contours(frac, 0.12);
            const Coordinate c = mapWidget_->map()->view()->center();
            const double half = mapWidget_->map()->view()->resolution() * 150.0;
            QVector<std::shared_ptr<maplite::Feature>> feats;
            int idx = 0;
            for (const auto& seg : lines) {
                if (seg.size() < 2) continue;
                QVector<maplite::Coordinate> coords;
                for (const auto& p : seg) {
                    coords.append(maplite::Coordinate(c.x + (p.x - 16.0) / 16.0 * half,
                                                      c.y + (p.y - 16.0) / 16.0 * half));
                }
                auto f = std::make_shared<maplite::Feature>(
                    QStringLiteral("contour-%1").arg(++idx),
                    std::make_shared<maplite::geom::LineString>(coords));
                f->properties().insert(QStringLiteral("name"), QStringLiteral(""));
                feats.append(f);
            }
            mapWidget_->demoVectorSource()->addFeatures(feats);
            statusLabel_->setText(QStringLiteral("RAS-06: 分形栅格 + 等高线 %1 条已添加到地图").arg(feats.size()));
            layerModel_->refresh();
            mapWidget_->update();
        });

        ex3->addAction(QStringLiteral("RAS-07 山体阴影与海平面模拟"), this, [this]() {
            using namespace maplite;
            maplite::style::DataTile dem;
            dem.width = 64;
            dem.height = 64;
            dem.bands = 1;
            dem.extent = maplite::Extent(-180, -90, 180, 90);
            dem.values.resize(64 * 64);
            for (int y = 0; y < 64; ++y) {
                for (int x = 0; x < 64; ++x) {
                    const double fx = (x - 32) / 14.0, fy = (y - 32) / 14.0;
                    dem.setAt(0, x, y, static_cast<float>(1200.0 * std::exp(-(fx * fx + fy * fy))));
                }
            }
            const QImage hill = maplite::style::RasterStyle::hillshade(dem, 315.0, 45.0, 1.0);
            const QImage flood = maplite::style::RasterStyle::flood(dem, 300.0, QColor(30, 120, 220, 230), true);
            const double lon = mapWidget_->centerLon(), lat = mapWidget_->centerLat();
            const maplite::Extent ext(lon - 0.6, lat - 0.4, lon + 0.6, lat + 0.4);
            mapWidget_->addImageLayer(hill, ext, QStringLiteral("EPSG:4326"), 0.8,
                                      QStringLiteral("example-hillshade"));
            mapWidget_->addImageLayer(flood, ext, QStringLiteral("EPSG:4326"), 0.6,
                                      QStringLiteral("example-flood"));
            layerModel_->refresh();
            statusLabel_->setText(QStringLiteral("RAS-07: 已添加山体阴影与海平面淹没模拟影像图层"));
        });

        ex3->addAction(QStringLiteral("STYLE-03/04/06 标签避让/Mapbox 样式/富文本"), this, [this]() {
            using namespace maplite;
            maplite::style::TextStyle base;
            base.fontSize = 15.0f;
            base.color = Qt::black;
            const auto spans = maplite::style::RichText::parse(
                QStringLiteral("<b>富文本</b> <span style=\"color:#d32f2f;font-size:20px\">红色大字</span><br/><i>斜体第二行</i>"), base);
            const QImage rich = maplite::style::RichText::renderToImage(spans, base, 260);
            auto* lbl = new QLabel(mapWidget_);
            lbl->setPixmap(QPixmap::fromImage(rich));
            const Coordinate pos = maplite::proj::fromLonLat(mapWidget_->centerLon(), mapWidget_->centerLat());
            mapWidget_->showOverlayPopup(QStringLiteral("example-richtext"), lbl, pos,
                                         maplite::OverlayPositioning::BottomCenter,
                                         QPointF(0.0, -20.0));
            statusLabel_->setText(QStringLiteral("STYLE-03/04/06: 富文本浮层已显示；标签避让器与 VectorTileLayer Mapbox 样式 API 可用"));
        });

        ex3->addAction(QStringLiteral("UI-05 无障碍摘要播报"), this, [this]() {
            statusLabel_->setText(QStringLiteral("UI-05: %1").arg(mapWidget_->accessibleSummary()));
        });
    }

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
