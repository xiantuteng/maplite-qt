#include "DemoAssets.h"
#include "MainWindow.h"

#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/layer/WindFieldLayer.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/MapControls.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/XYZTileSource.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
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
            icon.src = demoAssetPath(QStringLiteral("vector/marker_pin.png"));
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
            icon.src = demoAssetPath(QStringLiteral("vector/marker_pin.png"));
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

const char* kDemoStyleSheet = R"(
#leftPanel, #layerPanel { background: #f4f7fb; }
#leftPanel QLabel#panelTitle { font-size: 18px; font-weight: 700; color: #0f172a; }
#leftPanel QLabel#panelSubtitle { color: #475569; }
#leftPanel QLabel#panelMeta, #layerPanel QLabel#panelMeta { color: #64748b; font-size: 11px; }
#leftPanel QLabel#panelTitleSmall, #layerPanel QLabel#panelTitleSmall { font-size: 15px; font-weight: 700; color: #0f172a; }
#leftPanel QLabel#panelHint, #layerPanel QLabel#panelHint { color: #64748b; font-size: 11px; }
#leftPanel QLabel#fieldLabel, #layerPanel QLabel#fieldLabel { color: #334155; font-size: 12px; }
QLineEdit#demoSearch {
    background: #ffffff; border: 1px solid #cbd5e1; border-radius: 6px;
    padding: 5px 8px; color: #0f172a;
}
QLineEdit#demoSearch:focus { border-color: #3b82f6; }
QToolButton#sectionHeader {
    text-align: left; background: #e2e8f0; border: none; border-radius: 6px;
    padding: 6px 8px; font-weight: 700; color: #0f172a;
}
QToolButton#sectionHeader:hover { background: #cbd5e1; }
QPushButton[demo="true"] {
    text-align: left; background: #ffffff; border: 1px solid #dbe3ee;
    border-radius: 6px; padding: 6px 9px; color: #1e293b; font-size: 12px;
}
QPushButton[demo="true"]:hover { background: #eff6ff; border-color: #60a5fa; color: #1d4ed8; }
QPushButton[demo="true"]:pressed { background: #dbeafe; }
QPushButton[demo="true"][activeDemo="true"] {
    background: #dbeafe; border-color: #3b82f6; color: #1d4ed8; font-weight: 700;
}
QPushButton[quick="true"], QPushButton[layerBtn="true"] {
    background: #ffffff; border: 1px solid #cbd5e1; border-radius: 6px;
    padding: 5px 8px; color: #1e293b;
}
QPushButton[quick="true"]:hover, QPushButton[layerBtn="true"]:hover {
    background: #eff6ff; border-color: #60a5fa;
}
QPushButton[quick="true"]:disabled, QPushButton[layerBtn="true"]:disabled {
    color: #94a3b8; background: #f1f5f9; border-color: #e2e8f0;
}
QFrame#infoBox { background: #ffffff; border: 1px solid #dbe3ee; border-radius: 8px; }
QFrame#demoHintBox {
    background: #eef6ff; border: 1px solid #bfdbfe; border-radius: 8px;
}
#demoHintBox QLabel#demoHintTitle { font-weight: 700; color: #1e3a8a; font-size: 12px; }
#demoHintBox QLabel#demoHintUsage { color: #334155; font-size: 11px; }
QPushButton[exitBtn="true"] {
    background: #ffffff; border: 1px solid #93c5fd; border-radius: 6px;
    padding: 4px 8px; color: #1d4ed8; font-size: 11px;
}
QPushButton[exitBtn="true"]:hover { background: #dbeafe; border-color: #3b82f6; }
QPushButton[exitBtn="true"]:disabled {
    color: #94a3b8; background: #f1f5f9; border-color: #e2e8f0;
}
#layerPanel QListView#layerView {
    background: #ffffff; border: 1px solid #dbe3ee; border-radius: 8px;
    padding: 4px; color: #0f172a;
}
#layerPanel QListView#layerView::item { padding: 4px 2px; border-radius: 4px; }
#layerPanel QListView#layerView::item:selected { background: #dbeafe; color: #1e3a8a; }
#layerPanel QLabel#layerInfo { color: #334155; font-size: 12px; }
QDockWidget::title {
    background: #1e293b; color: #f8fafc; padding: 8px 10px; font-weight: 700;
}
)";

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    buildUi();
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("MapLiteQt Demo — SDK 能力全景"));
    setStyleSheet(QString::fromLatin1(kDemoStyleSheet));

    mapWidget_ = new maplite::qt::MapWidget(this);
    setCentralWidget(mapWidget_);
    mapWidget_->flyTo(116.3974, 39.9093, 11.0, 50.0);
    mapWidget_->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    // Seed demo assets for interactive verification.
    mapWidget_->loadGeoJsonFile(demoAssetPath(QStringLiteral("vector/demo_features.geojson")));
    mapWidget_->setVerticalExaggeration(5.0);
    mapWidget_->setOnlineTerrainEnabled(true);
    mapWidget_->loadModelFile(demoAssetPath(QStringLiteral("models/landmark_tower.obj")),
                              116.3974, 39.9093);
    if (auto models = mapWidget_->map()->model3DLayer()) {
        if (!models->instances().isEmpty()) {
            lastLoadedModelId_ = models->instances().last().id;
        }
    }

    layerModel_ = new maplite::qt::LayerListModel(this);
    layerModel_->setMap(mapWidget_->map());

    statusLabel_ = new QLabel(QStringLiteral("就绪 — 左侧选择 SDK 功能，右侧管理图层"), this);
    statusBar()->addWidget(statusLabel_, 1);

    windAnimTimer_ = new QTimer(this);
    windAnimTimer_->setInterval(50);
    connect(windAnimTimer_, &QTimer::timeout, this, [this]() {
        auto layer = mapWidget_->map()->layerById(QStringLiteral("example-wind"));
        auto wind = std::dynamic_pointer_cast<maplite::layer::WindFieldLayer>(layer);
        if (!wind) {
            windAnimTimer_->stop();
            return;
        }
        wind->advanceAnimation(0.06);
        mapWidget_->update();
    });

    auto* leftDock = new QDockWidget(QStringLiteral("SDK 功能演示"), this);
    leftDock->setObjectName(QStringLiteral("sdkDock"));
    leftDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    leftDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    leftDock->setWidget(createLeftPanel());
    leftDock->setMinimumWidth(340);
    addDockWidget(Qt::LeftDockWidgetArea, leftDock);

    auto* rightDock = new QDockWidget(QStringLiteral("图层"), this);
    rightDock->setObjectName(QStringLiteral("layerDock"));
    rightDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    rightDock->setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
    rightDock->setWidget(createRightPanel());
    rightDock->setMinimumWidth(260);
    addDockWidget(Qt::RightDockWidgetArea, rightDock);

    // ---- MapWidget 信号反馈 -------------------------------------------------
    connect(mapWidget_, &maplite::qt::MapWidget::cursorGeoMoved, this, &MainWindow::onCursorMoved);
    connect(mapWidget_, &maplite::qt::MapWidget::featureClicked, this,
            &MainWindow::onFeatureClicked);
    connect(mapWidget_, &maplite::qt::MapWidget::terrainLoaded, this, [this](const QString& path) {
        setStatus(QStringLiteral("地形已加载: %1").arg(path));
        refreshLayerPanel();
    });
    connect(mapWidget_, &maplite::qt::MapWidget::modelLoaded, this,
            [this](const QString& id, const QString& path) {
                lastLoadedModelId_ = id;
                setStatus(QStringLiteral("模型已加载: %1").arg(path));
                refreshLayerPanel();
            });
    connect(mapWidget_, &maplite::qt::MapWidget::modelClicked, this,
            [this](const QString& id) {
                setStatus(QStringLiteral("拾取模型: %1").arg(id));
            });
    connect(mapWidget_, &maplite::qt::MapWidget::tiles3DLoaded, this,
            [this](const QString& url, int tileCount) {
                setStatus(
                    QStringLiteral("3D Tiles 已加载: %1 (%2 个瓦片节点)").arg(url).arg(tileCount));
                refreshLayerPanel();
            });
    connect(mapWidget_, &maplite::qt::MapWidget::tiles3DLoadFailed, this,
            [this](const QString& error) {
                setStatus(QStringLiteral("3D Tiles 加载失败: %1").arg(error));
            });
    connect(mapWidget_, &maplite::qt::MapWidget::tiles3DClicked, this,
            [this](const QString& layerId, const QString& tileId, double lon, double lat,
                   double elev) {
                setStatus(QStringLiteral("3D Tiles 拾取: %1/%2  Lon %3 Lat %4 H %5")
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
                setStatus(QStringLiteral("星系: %1 — %2").arg(name, info));
            });
    connect(mapWidget_, &maplite::qt::MapWidget::celestialClicked, this,
            [this](const QString& id, const QString& name, const QString& info) {
                Q_UNUSED(id);
                const QString text = QStringLiteral("%1\n%2").arg(name, info);
                setStatus(QStringLiteral("已选中星系: %1 — %2").arg(name, info));
                QToolTip::showText(QCursor::pos(), text, mapWidget_);
            });
    connect(mapWidget_, &maplite::qt::MapWidget::onlineTerrainChanged, this,
            [this](bool enabled) {
                if (onlineTerrainCheck_ && onlineTerrainCheck_->isChecked() != enabled) {
                    const QSignalBlocker blocker(onlineTerrainCheck_);
                    onlineTerrainCheck_->setChecked(enabled);
                }
                setStatus(enabled ? QStringLiteral("全球在线高程已启用 (AWS Terrarium)")
                                  : QStringLiteral("全球在线高程已关闭"));
                refreshLayerPanel();
            });
    connect(mapWidget_->map(), &maplite::Map::layersChanged, this, [this]() {
        updateLayerPanelInfo();
        if (demoCountLabel_) {
            demoCountLabel_->setText(QStringLiteral("%1 个演示 · 52/52 REQ 能力覆盖 · 当前 %2 个图层")
                                         .arg(entries_.size())
                                         .arg(mapWidget_->map()->layerCount()));
        }
    });

    refreshLayerPanel();
    onSymbolModeChanged(0);
}

QWidget* MainWindow::createLeftPanel()
{
    auto* panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("leftPanel"));
    auto* root = new QVBoxLayout(panel);
    root->setContentsMargins(10, 10, 10, 8);
    root->setSpacing(6);

    auto* title = new QLabel(QStringLiteral("MapLiteQt SDK"), panel);
    title->setObjectName(QStringLiteral("panelTitle"));
    auto* subtitle = new QLabel(
        QStringLiteral("纯原生 Qt 二三维一体地图 · 完整能力演示（点击按钮体验）"), panel);
    subtitle->setObjectName(QStringLiteral("panelSubtitle"));
    subtitle->setWordWrap(true);
    demoCountLabel_ = new QLabel(QStringLiteral("正在加载演示能力…"), panel);
    demoCountLabel_->setObjectName(QStringLiteral("panelMeta"));

    searchEdit_ = new QLineEdit(panel);
    searchEdit_->setObjectName(QStringLiteral("demoSearch"));
    searchEdit_->setPlaceholderText(QStringLiteral("搜索功能或 REQ 编号（如 LAYER、STYLE-01）"));
    searchEdit_->setClearButtonEnabled(true);
    connect(searchEdit_, &QLineEdit::textChanged, this, &MainWindow::onDemoSearchChanged);

    root->addWidget(title);
    root->addWidget(subtitle);
    root->addWidget(demoCountLabel_);
    root->addWidget(searchEdit_);

    demoHintBox_ = new QFrame(panel);
    demoHintBox_->setObjectName(QStringLiteral("demoHintBox"));
    auto* hintLayout = new QVBoxLayout(demoHintBox_);
    hintLayout->setContentsMargins(9, 7, 9, 8);
    hintLayout->setSpacing(4);
    auto* hintHeader = new QHBoxLayout();
    hintHeader->setSpacing(6);
    demoHintTitle_ = new QLabel(QStringLiteral("用法提示"), demoHintBox_);
    demoHintTitle_->setObjectName(QStringLiteral("demoHintTitle"));
    demoHintTitle_->setAccessibleName(QStringLiteral("当前演示"));
    demoHintTitle_->setWordWrap(true);
    demoHintTitle_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    exitDemoButton_ = new QPushButton(QStringLiteral("退出演示"), demoHintBox_);
    exitDemoButton_->setObjectName(QStringLiteral("exitDemoButton"));
    exitDemoButton_->setProperty("exitBtn", true);
    exitDemoButton_->setToolTip(QStringLiteral("退出当前演示并恢复演示前状态"));
    exitDemoButton_->setEnabled(false);
    exitAllDemosButton_ = new QPushButton(QStringLiteral("全部退出"), demoHintBox_);
    exitAllDemosButton_->setObjectName(QStringLiteral("exitAllDemosButton"));
    exitAllDemosButton_->setProperty("exitBtn", true);
    exitAllDemosButton_->setToolTip(QStringLiteral("退出所有处于激活状态的演示并恢复初始状态"));
    exitAllDemosButton_->setVisible(false);
    hintHeader->addWidget(demoHintTitle_, 1);
    hintHeader->addWidget(exitDemoButton_);
    hintHeader->addWidget(exitAllDemosButton_);
    hintLayout->addLayout(hintHeader);
    demoHintUsage_ = new QLabel(
        QStringLiteral("点击任意演示按钮开始；进入模式后此处显示用法提示，并可一键退出恢复。"),
        demoHintBox_);
    demoHintUsage_->setObjectName(QStringLiteral("demoHintUsage"));
    demoHintUsage_->setAccessibleName(QStringLiteral("演示用法提示"));
    demoHintUsage_->setWordWrap(true);
    hintLayout->addWidget(demoHintUsage_);
    root->addWidget(demoHintBox_);
    connect(exitDemoButton_, &QPushButton::clicked, this, &MainWindow::exitActiveDemo);
    connect(exitAllDemosButton_, &QPushButton::clicked, this, &MainWindow::exitAllDemos);

    auto* scroll = new QScrollArea(panel);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("scrollContent"));
    sectionsLayout_ = new QVBoxLayout(content);
    sectionsLayout_->setContentsMargins(0, 2, 4, 4);
    sectionsLayout_->setSpacing(6);
    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    buildQuickControls();
    addSectionDemos();
    sectionsLayout_->addStretch(1);

    if (demoCountLabel_) {
        demoCountLabel_->setText(QStringLiteral("%1 个演示 · 52/52 REQ 能力覆盖 · 当前 %2 个图层")
                                     .arg(entries_.size())
                                     .arg(mapWidget_->map()->layerCount()));
    }
    return panel;
}

void MainWindow::buildQuickControls()
{
    DemoSection* s = addSection(QStringLiteral("快速控制"), false);
    QVBoxLayout* layout = s->layout;

    auto makeBtn = [this](const QString& text, const QString& tip, std::function<void()> fn) {
        auto* b = new QPushButton(text, this);
        b->setProperty("quick", true);
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QPushButton::clicked, this, [fn]() {
            if (fn) {
                fn();
            }
        });
        return b;
    };

    auto* row1 = new QHBoxLayout();
    row1->setSpacing(6);
    row1->addWidget(makeBtn(QStringLiteral("2D/3D 切换"),
                            QStringLiteral("在二维平面与三维地球之间切换"),
                            [this]() { onModeToggle(); }));
    row1->addWidget(makeBtn(QStringLiteral("重置视角"),
                            QStringLiteral("旋转与倾斜归零"),
                            [this]() {
                                mapWidget_->setRotationDeg(0.0);
                                mapWidget_->setPitchDeg(0.0);
                                setStatus(QStringLiteral("视角已重置（Rotation 0°, Pitch 0°）"));
                            }));
    layout->addLayout(row1);

    auto* row2 = new QHBoxLayout();
    row2->setSpacing(6);
    row2->addWidget(makeBtn(QStringLiteral("缩放 +"), QStringLiteral("放大一级"),
                            [this]() { mapWidget_->zoomIn(); }));
    row2->addWidget(makeBtn(QStringLiteral("缩放 -"), QStringLiteral("缩小一级"),
                            [this]() { mapWidget_->zoomOut(); }));
    layout->addLayout(row2);

    auto* form = new QGridLayout();
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(6);
    auto addField = [this, form](int row, const QString& label, QComboBox* combo) {
        auto* l = new QLabel(label, this);
        l->setObjectName(QStringLiteral("fieldLabel"));
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        form->addWidget(l, row, 0);
        form->addWidget(combo, row, 1);
    };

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
    addField(0, QStringLiteral("底图"), baseMapCombo_);
    connect(baseMapCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onBaseMapChanged);

    projectionCombo_ = new QComboBox(this);
    projectionCombo_->addItem(QStringLiteral("EPSG:3857"), QStringLiteral("EPSG:3857"));
    projectionCombo_->addItem(QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:4326"));
    projectionCombo_->addItem(QStringLiteral("EPSG:3395"), QStringLiteral("EPSG:3395"));
    projectionCombo_->addItem(QStringLiteral("EPSG:32650"), QStringLiteral("EPSG:32650"));
    addField(1, QStringLiteral("投影"), projectionCombo_);
    connect(projectionCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onProjectionChanged);

    scaleCombo_ = new QComboBox(this);
    scaleCombo_->addItem(QStringLiteral("自动"), 0);
    scaleCombo_->addItem(QStringLiteral("100%"), 100);
    scaleCombo_->addItem(QStringLiteral("125%"), 125);
    scaleCombo_->addItem(QStringLiteral("150%"), 150);
    scaleCombo_->addItem(QStringLiteral("200%"), 200);
    addField(2, QStringLiteral("显示倍率"), scaleCombo_);
    connect(scaleCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                mapWidget_->setDisplayScalePercent(scaleCombo_->itemData(index).toInt());
                setStatus(QStringLiteral("显示倍率：%1（实际像素比 %2）")
                              .arg(scaleCombo_->currentText())
                              .arg(mapWidget_->effectivePixelRatio(), 0, 'f', 2));
            });

    exagCombo_ = new QComboBox(this);
    exagCombo_->addItem(QStringLiteral("1x"), 1.0);
    exagCombo_->addItem(QStringLiteral("3x"), 3.0);
    exagCombo_->addItem(QStringLiteral("5x"), 5.0);
    exagCombo_->addItem(QStringLiteral("10x"), 10.0);
    exagCombo_->addItem(QStringLiteral("20x"), 20.0);
    exagCombo_->setCurrentIndex(2); // 5x default
    addField(3, QStringLiteral("高程夸张"), exagCombo_);
    connect(exagCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                mapWidget_->setVerticalExaggeration(exagCombo_->itemData(index).toDouble());
                setStatus(QStringLiteral("高程夸张：%1").arg(exagCombo_->currentText()));
            });
    layout->addLayout(form);

    auto* checks = new QGridLayout();
    checks->setHorizontalSpacing(8);
    checks->setVerticalSpacing(4);
    auto addCheck = [this, checks](QCheckBox* check, int row, int col) {
        check->setProperty("quickCheck", true);
        checks->addWidget(check, row, col);
    };

    previewCheck_ = new QCheckBox(QStringLiteral("预览缓存"), this);
    previewCheck_->setToolTip(QStringLiteral("低清父级瓦片预览，加载更快"));
    previewCheck_->setChecked(mapWidget_->tilePreviewEnabled());
    addCheck(previewCheck_, 0, 0);
    connect(previewCheck_, &QCheckBox::toggled, mapWidget_,
            &maplite::qt::MapWidget::setTilePreviewEnabled);

    labelCheck_ = new QCheckBox(QStringLiteral("清晰文字"), this);
    labelCheck_->setToolTip(QStringLiteral("屏幕空间矢量注记（高分屏更清晰）"));
    labelCheck_->setChecked(mapWidget_->screenSpaceLabelsEnabled());
    addCheck(labelCheck_, 0, 1);
    connect(labelCheck_, &QCheckBox::toggled, mapWidget_,
            &maplite::qt::MapWidget::setScreenSpaceLabelsEnabled);

    onlineTerrainCheck_ = new QCheckBox(QStringLiteral("在线高程"), this);
    onlineTerrainCheck_->setToolTip(
        QStringLiteral("启用 AWS Terrarium 全球在线高程服务（2D 晕渲叠加 / 3D 地形起伏）"));
    onlineTerrainCheck_->setChecked(mapWidget_->onlineTerrainEnabled());
    addCheck(onlineTerrainCheck_, 1, 0);
    connect(onlineTerrainCheck_, &QCheckBox::toggled, mapWidget_,
            &maplite::qt::MapWidget::setOnlineTerrainEnabled);

    fpsCheck_ = new QCheckBox(QStringLiteral("帧率 HUD"), this);
    fpsCheck_->setToolTip(QStringLiteral("在地图视图右上角显示当前帧率与帧率曲线"));
    fpsCheck_->setChecked(mapWidget_->fpsDisplayEnabled());
    addCheck(fpsCheck_, 1, 1);
    connect(fpsCheck_, &QCheckBox::toggled, mapWidget_,
            &maplite::qt::MapWidget::setFpsDisplayEnabled);

    scaleCheck_ = new QCheckBox(QStringLiteral("比例尺"), this);
    scaleCheck_->setToolTip(QStringLiteral("左下角比例尺控件"));
    scaleCheck_->setChecked(mapWidget_->scaleLineEnabled());
    addCheck(scaleCheck_, 2, 0);
    connect(scaleCheck_, &QCheckBox::toggled, this, &MainWindow::onScaleLineToggled);

    diskCacheCheck_ = new QCheckBox(QStringLiteral("磁盘缓存"), this);
    diskCacheCheck_->setToolTip(QStringLiteral("瓦片源磁盘缓存（目录：%1）")
                                    .arg(mapWidget_->tileCacheDirectory()));
    diskCacheCheck_->setChecked(mapWidget_->diskCacheEnabled());
    addCheck(diskCacheCheck_, 2, 1);
    connect(diskCacheCheck_, &QCheckBox::toggled, this, &MainWindow::onDiskCacheToggled);

    layout->addLayout(checks);
}

QWidget* MainWindow::createRightPanel()
{
    auto* panel = new QWidget(this);
    panel->setObjectName(QStringLiteral("layerPanel"));
    auto* root = new QVBoxLayout(panel);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto* headerRow = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("图层列表"), panel);
    title->setObjectName(QStringLiteral("panelTitleSmall"));
    layerCountLabel_ = new QLabel(QStringLiteral("图层 0 个"), panel);
    layerCountLabel_->setObjectName(QStringLiteral("panelMeta"));
    headerRow->addWidget(title);
    headerRow->addStretch(1);
    headerRow->addWidget(layerCountLabel_);
    root->addLayout(headerRow);

    layerView_ = new QListView(panel);
    layerView_->setObjectName(QStringLiteral("layerView"));
    layerView_->setModel(layerModel_);
    layerView_->setSelectionMode(QAbstractItemView::SingleSelection);
    layerView_->setEditTriggers(QAbstractItemView::DoubleClicked
                                | QAbstractItemView::EditKeyPressed);
    layerView_->setAlternatingRowColors(true);
    layerView_->setUniformItemSizes(false);
    layerView_->setMinimumHeight(180);
    layerView_->setToolTip(QStringLiteral("勾选切换显隐；双击名称重命名；选中后可调整透明度、顺序或删除"));
    root->addWidget(layerView_, 1);

    auto* hint = new QLabel(QStringLiteral("勾选显隐 · 双击重命名 · 选中后可调整"), panel);
    hint->setObjectName(QStringLiteral("panelHint"));
    root->addWidget(hint);

    auto* infoBox = new QFrame(panel);
    infoBox->setObjectName(QStringLiteral("infoBox"));
    auto* infoLayout = new QVBoxLayout(infoBox);
    infoLayout->setContentsMargins(10, 8, 10, 10);
    infoLayout->setSpacing(6);

    layerInfoLabel_ = new QLabel(QStringLiteral("未选择图层"), infoBox);
    layerInfoLabel_->setObjectName(QStringLiteral("layerInfo"));
    layerInfoLabel_->setWordWrap(true);
    infoLayout->addWidget(layerInfoLabel_);

    auto* opacityRow = new QHBoxLayout();
    auto* opacityLabel = new QLabel(QStringLiteral("透明度"), infoBox);
    opacityLabel->setObjectName(QStringLiteral("fieldLabel"));
    opacitySlider_ = new QSlider(Qt::Horizontal, infoBox);
    opacitySlider_->setRange(0, 100);
    opacitySlider_->setValue(100);
    opacityValueLabel_ = new QLabel(QStringLiteral("—"), infoBox);
    opacityValueLabel_->setMinimumWidth(36);
    opacityValueLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opacityRow->addWidget(opacityLabel);
    opacityRow->addWidget(opacitySlider_, 1);
    opacityRow->addWidget(opacityValueLabel_);
    infoLayout->addLayout(opacityRow);

    auto* orderRow = new QHBoxLayout();
    orderRow->setSpacing(6);
    layerMoveUpButton_ = new QPushButton(QStringLiteral("上移"), infoBox);
    layerMoveUpButton_->setProperty("layerBtn", true);
    layerMoveUpButton_->setToolTip(QStringLiteral("提高图层 zIndex 顺序"));
    layerMoveDownButton_ = new QPushButton(QStringLiteral("下移"), infoBox);
    layerMoveDownButton_->setProperty("layerBtn", true);
    layerMoveDownButton_->setToolTip(QStringLiteral("降低图层 zIndex 顺序"));
    layerRemoveButton_ = new QPushButton(QStringLiteral("删除"), infoBox);
    layerRemoveButton_->setProperty("layerBtn", true);
    layerRemoveButton_->setToolTip(QStringLiteral("从地图移除选中图层"));
    orderRow->addWidget(layerMoveUpButton_);
    orderRow->addWidget(layerMoveDownButton_);
    orderRow->addWidget(layerRemoveButton_);
    infoLayout->addLayout(orderRow);

    auto* cleanupButton = new QPushButton(QStringLiteral("清理示例图层"), infoBox);
    cleanupButton->setProperty("layerBtn", true);
    cleanupButton->setToolTip(QStringLiteral("移除所有 example-* 示例图层并关闭放大镜"));
    infoLayout->addWidget(cleanupButton);
    root->addWidget(infoBox);

    connect(opacitySlider_, &QSlider::valueChanged, this, &MainWindow::onLayerOpacityChanged);
    connect(layerMoveUpButton_, &QPushButton::clicked, this, &MainWindow::onLayerMoveUp);
    connect(layerMoveDownButton_, &QPushButton::clicked, this, &MainWindow::onLayerMoveDown);
    connect(layerRemoveButton_, &QPushButton::clicked, this, &MainWindow::onRemoveLayer);
    connect(cleanupButton, &QPushButton::clicked, this, &MainWindow::onClearExampleLayers);
    connect(layerView_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex&, const QModelIndex&) { onLayerSelectionChanged(); });
    connect(layerModel_, &QAbstractItemModel::modelReset, this,
            [this]() { updateLayerPanelInfo(); });

    updateLayerPanelInfo();
    return panel;
}

MainWindow::DemoSection* MainWindow::addSection(const QString& title, bool filterable)
{
    auto* section = new DemoSection();
    section->filterable = filterable;

    section->header = new QToolButton(this);
    section->header->setObjectName(QStringLiteral("sectionHeader"));
    section->header->setText(title);
    section->header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    section->header->setArrowType(Qt::DownArrow);
    section->header->setCheckable(true);
    section->header->setChecked(true);
    section->header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    section->header->setCursor(Qt::PointingHandCursor);

    section->body = new QWidget(this);
    section->body->setObjectName(QStringLiteral("sectionBody"));
    section->layout = new QVBoxLayout(section->body);
    section->layout->setContentsMargins(4, 4, 4, 8);
    section->layout->setSpacing(5);

    sectionsLayout_->addWidget(section->header);
    sectionsLayout_->addWidget(section->body);
    connect(section->header, &QToolButton::toggled, this, [this, section](bool checked) {
        section->header->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow);
        updateSectionVisibility(section);
    });
    sections_.append(section);
    return section;
}

QPushButton* MainWindow::addDemoButton(DemoSection* section, const QString& code,
                                       const QString& title, const QString& description,
                                       std::function<void()> action, const QString& usage,
                                       std::function<void()> exitAction,
                                       const QString& exclusiveGroup)
{
    const QString effectiveUsage = usage.trimmed().isEmpty()
        ? QStringLiteral("点击按钮执行示例，结果见状态栏。")
        : usage.trimmed();
    auto* btn = new QPushButton(QStringLiteral("%1  %2").arg(code, title), this);
    btn->setProperty("demo", true);
    btn->setToolTip(QStringLiteral("%1\n用法：%2\n[%3]").arg(description, effectiveUsage, code));
    btn->setStatusTip(QStringLiteral("用法：%1").arg(effectiveUsage));
    btn->setAccessibleName(QStringLiteral("%1 %2").arg(code, title));
    btn->setAccessibleDescription(effectiveUsage);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    btn->setMinimumHeight(32);
    section->layout->addWidget(btn);
    auto* entry = new DemoEntry();
    entry->button = btn;
    entry->section = section;
    entry->code = code;
    entry->title = title;
    entry->usage = effectiveUsage;
    entry->exclusiveGroup = exclusiveGroup;
    entry->action = std::move(action);
    entry->exitAction = std::move(exitAction);
    entry->haystack = code + QLatin1Char(' ') + title + QLatin1Char(' ') + description
        + QLatin1Char(' ') + effectiveUsage;
    entries_.append(entry);
    connect(btn, &QPushButton::clicked, this, [this, entry]() { runDemoEntry(entry); });
    return btn;
}

void MainWindow::runDemoEntry(DemoEntry* entry)
{
    if (!entry) {
        return;
    }
    // 同组互斥演示：进入新演示前先退出同组旧演示，避免交互/控件叠加冲突。
    if (!entry->exclusiveGroup.isEmpty()) {
        QVector<DemoEntry*> toExit;
        for (DemoEntry* other : activeDemos_) {
            if (other && other != entry && other->exclusiveGroup == entry->exclusiveGroup) {
                toExit.append(other);
            }
        }
        for (int i = toExit.size() - 1; i >= 0; --i) {
            DemoEntry* other = toExit.at(i);
            if (other->exitAction) {
                other->exitAction();
            }
            activeDemos_.removeAll(other);
        }
    }
    if (entry->action) {
        entry->action();
    }
    if (entry->exitAction && !activeDemos_.contains(entry)) {
        activeDemos_.append(entry);
    }
    currentEntry_ = entry;
    updateDemoHint();
}

void MainWindow::exitActiveDemo()
{
    if (!currentEntry_) {
        return;
    }
    DemoEntry* entry = currentEntry_;
    const QString label = QStringLiteral("%1 %2").arg(entry->code, entry->title);
    if (entry->exitAction) {
        entry->exitAction();
        activeDemos_.removeAll(entry);
        currentEntry_ = activeDemos_.isEmpty() ? nullptr : activeDemos_.last();
        setStatus(QStringLiteral("已退出演示：%1").arg(label));
    } else {
        currentEntry_ = activeDemos_.isEmpty() ? nullptr : activeDemos_.last();
        setStatus(QStringLiteral("已结束演示：%1").arg(label));
    }
    updateDemoHint();
}

void MainWindow::exitAllDemos()
{
    const QVector<DemoEntry*> active = activeDemos_;
    for (int i = active.size() - 1; i >= 0; --i) {
        if (active.at(i) && active.at(i)->exitAction) {
            active.at(i)->exitAction();
        }
    }
    const int count = activeDemos_.size();
    activeDemos_.clear();
    const bool hadCurrent = currentEntry_ != nullptr;
    currentEntry_ = nullptr;
    updateDemoHint();
    setStatus(count > 0 ? QStringLiteral("已退出全部 %1 个演示").arg(count)
                        : (hadCurrent ? QStringLiteral("演示提示已关闭")
                                      : QStringLiteral("当前没有激活的演示")));
}

void MainWindow::updateDemoHint()
{
    if (!demoHintBox_) {
        return;
    }
    for (DemoEntry* entry : entries_) {
        if (!entry || !entry->button) {
            continue;
        }
        const bool active = entry == currentEntry_;
        if (entry->button->property("activeDemo").toBool() == active) {
            continue;
        }
        entry->button->setProperty("activeDemo", active);
        entry->button->style()->unpolish(entry->button);
        entry->button->style()->polish(entry->button);
    }
    if (!currentEntry_) {
        demoHintTitle_->setText(QStringLiteral("用法提示"));
        demoHintUsage_->setText(
            QStringLiteral("点击任意演示按钮开始；进入模式后此处显示用法提示，并可一键退出恢复。"));
        exitDemoButton_->setEnabled(false);
        exitAllDemosButton_->setVisible(false);
        return;
    }
    demoHintTitle_->setText(
        QStringLiteral("当前演示：%1 %2").arg(currentEntry_->code, currentEntry_->title));
    demoHintUsage_->setText(QStringLiteral("用法：%1").arg(currentEntry_->usage));
    exitDemoButton_->setEnabled(true);
    exitDemoButton_->setText(currentEntry_->exitAction ? QStringLiteral("退出演示")
                                                       : QStringLiteral("结束演示"));
    const bool otherActive = !activeDemos_.isEmpty()
        && (activeDemos_.size() > 1
            || (activeDemos_.first() != currentEntry_));
    exitAllDemosButton_->setVisible(otherActive);
    if (otherActive) {
        exitAllDemosButton_->setText(QStringLiteral("全部退出 (%1)").arg(activeDemos_.size()));
    }
}

int MainWindow::removeDemoFeatures(const QString& tag)
{
    if (!mapWidget_ || !mapWidget_->demoVectorSource()) {
        return 0;
    }
    auto* source = mapWidget_->demoVectorSource();
    QStringList ids;
    for (const auto& feature : source->features()) {
        if (feature && feature->property(QStringLiteral("example")).toString() == tag) {
            ids.append(feature->id());
        }
    }
    for (const QString& id : ids) {
        source->removeFeature(id);
        if (selectedFeature_ && selectedFeature_->id() == id) {
            selectedFeature_.reset();
            if (selectedFeatureLabel_) {
                selectedFeatureLabel_->setText(QStringLiteral("选中: 无"));
            }
        }
    }
    if (!ids.isEmpty()) {
        mapWidget_->update();
    }
    return ids.size();
}

void MainWindow::resetVectorLayerStyle()
{
    if (!mapWidget_ || !mapWidget_->map()) {
        return;
    }
    auto layer = std::dynamic_pointer_cast<maplite::layer::VectorLayer>(
        mapWidget_->map()->layerById(QStringLiteral("vectors")));
    if (layer) {
        layer->setFilter({});
    }
    onSymbolModeChanged(symbolCombo_ ? symbolCombo_->currentIndex() : 0);
}

void MainWindow::removeExampleLayer(const QString& id)
{
    if (!mapWidget_ || !mapWidget_->map() || id.isEmpty()) {
        return;
    }
    if (mapWidget_->map()->removeLayer(id)) {
        refreshLayerPanel();
        mapWidget_->update();
    }
}

void MainWindow::updateSectionVisibility(DemoSection* section)
{
    if (!section) {
        return;
    }
    if (!section->filterable) {
        section->header->setVisible(true);
        section->body->setVisible(section->header->isChecked());
        return;
    }
    section->header->setVisible(section->hasMatches);
    section->body->setVisible(section->hasMatches && section->header->isChecked());
}

void MainWindow::applyDemoFilter(const QString& text)
{
    const QString needle = text.trimmed();
    const bool empty = needle.isEmpty();
    for (DemoEntry* entry : entries_) {
        const bool match = empty || entry->haystack.contains(needle, Qt::CaseInsensitive);
        entry->button->setVisible(match);
    }
    for (DemoSection* section : sections_) {
        if (!section->filterable) {
            continue;
        }
        bool any = false;
        for (DemoEntry* entry : entries_) {
            if (entry->section == section && !entry->button->isHidden()) {
                any = true;
                break;
            }
        }
        section->hasMatches = any;
        if (any && !empty && !section->header->isChecked()) {
            section->header->setChecked(true); // triggers updateSectionVisibility
        } else {
            updateSectionVisibility(section);
        }
    }
}

void MainWindow::onDemoSearchChanged(const QString& text)
{
    applyDemoFilter(text);
}

void MainWindow::onScaleLineToggled(bool checked)
{
    mapWidget_->setScaleLineEnabled(checked);
    setStatus(checked ? QStringLiteral("比例尺控件已显示") : QStringLiteral("比例尺控件已隐藏"));
}

void MainWindow::onDiskCacheToggled(bool checked)
{
    mapWidget_->setDiskCacheEnabled(checked);
    setStatus(checked ? QStringLiteral("磁盘缓存已启用：%1").arg(mapWidget_->tileCacheDirectory())
                      : QStringLiteral("磁盘缓存已关闭"));
}

void MainWindow::setStatus(const QString& text)
{
    if (statusLabel_) {
        statusLabel_->setText(text);
    }
}

void MainWindow::refreshLayerPanel()
{
    if (layerModel_) {
        layerModel_->refresh();
    }
    updateLayerPanelInfo();
}

int MainWindow::selectedLayerRow() const
{
    if (!layerView_ || !layerView_->selectionModel()) {
        return -1;
    }
    const QModelIndex idx = layerView_->currentIndex();
    if (!idx.isValid()) {
        return -1;
    }
    return idx.row();
}

QString MainWindow::layerTypeName(int type) const
{
    switch (static_cast<maplite::LayerType>(type)) {
    case maplite::LayerType::Tile:
        return QStringLiteral("瓦片");
    case maplite::LayerType::Vector:
        return QStringLiteral("矢量");
    case maplite::LayerType::VectorTile:
        return QStringLiteral("矢量瓦片");
    case maplite::LayerType::Terrain:
        return QStringLiteral("地形");
    case maplite::LayerType::Model3D:
        return QStringLiteral("三维模型");
    case maplite::LayerType::LayerGroup:
        return QStringLiteral("图层组");
    case maplite::LayerType::Tile3D:
        return QStringLiteral("3D Tiles");
    case maplite::LayerType::Heatmap:
        return QStringLiteral("热力图");
    case maplite::LayerType::WindField:
        return QStringLiteral("风场");
    case maplite::LayerType::GpuPoint:
        return QStringLiteral("GPU 批量点");
    default:
        return QStringLiteral("未知");
    }
}

void MainWindow::updateLayerPanelInfo()
{
    if (!mapWidget_ || !mapWidget_->map()) {
        return;
    }
    const int count = mapWidget_->map()->layerCount();
    if (layerCountLabel_) {
        layerCountLabel_->setText(QStringLiteral("图层 %1 个").arg(count));
    }
    const int row = selectedLayerRow();
    const auto layer = row >= 0 ? mapWidget_->map()->layerAt(row) : nullptr;
    if (layerInfoLabel_) {
        if (layer) {
            layerInfoLabel_->setText(
                QStringLiteral("%1\nID: %2 · 类型: %3 · zIndex: %4")
                    .arg(layer->name().isEmpty() ? layer->id() : layer->name(),
                         layer->id(), layerTypeName(static_cast<int>(layer->layerType())))
                    .arg(layer->zIndex()));
        } else {
            layerInfoLabel_->setText(QStringLiteral("未选择图层"));
        }
    }
    if (opacitySlider_) {
        const QSignalBlocker blocker(opacitySlider_);
        opacitySlider_->setEnabled(layer != nullptr);
        opacitySlider_->setValue(layer ? qRound(layer->opacity() * 100.0) : 100);
    }
    if (opacityValueLabel_) {
        opacityValueLabel_->setText(
            layer ? QStringLiteral("%1%").arg(qRound(layer->opacity() * 100.0))
                  : QStringLiteral("—"));
    }
    if (layerMoveUpButton_) {
        layerMoveUpButton_->setEnabled(layer != nullptr && row > 0);
    }
    if (layerMoveDownButton_) {
        layerMoveDownButton_->setEnabled(layer != nullptr && row + 1 < count);
    }
    if (layerRemoveButton_) {
        layerRemoveButton_->setEnabled(layer != nullptr);
    }
}

void MainWindow::onLayerSelectionChanged()
{
    updateLayerPanelInfo();
}

void MainWindow::onLayerOpacityChanged(int value)
{
    const int row = selectedLayerRow();
    if (row < 0 || !layerModel_) {
        return;
    }
    const QModelIndex idx = layerModel_->index(row, 0);
    layerModel_->setData(idx, value / 100.0, maplite::qt::LayerListModel::OpacityRole);
    if (opacityValueLabel_) {
        opacityValueLabel_->setText(QStringLiteral("%1%").arg(value));
    }
    if (auto layer = mapWidget_->map()->layerAt(row)) {
        if (layerInfoLabel_) {
            layerInfoLabel_->setText(
                QStringLiteral("%1\nID: %2 · 类型: %3 · zIndex: %4")
                    .arg(layer->name().isEmpty() ? layer->id() : layer->name(),
                         layer->id(), layerTypeName(static_cast<int>(layer->layerType())))
                    .arg(layer->zIndex()));
        }
    }
    mapWidget_->update();
}

void MainWindow::onLayerMoveUp()
{
    const int row = selectedLayerRow();
    if (row <= 0 || !layerModel_) {
        return;
    }
    const QString id = layerModel_->data(layerModel_->index(row, 0),
                                         maplite::qt::LayerListModel::LayerIdRole).toString();
    if (!layerModel_->moveLayerUp(row)) {
        return;
    }
    layerModel_->refresh();
    for (int r = 0; r < mapWidget_->map()->layerCount(); ++r) {
        auto layer = mapWidget_->map()->layerAt(r);
        if (layer && layer->id() == id) {
            layerView_->setCurrentIndex(layerModel_->index(r, 0));
            break;
        }
    }
    updateLayerPanelInfo();
    setStatus(QStringLiteral("已上移图层：%1").arg(id));
}

void MainWindow::onLayerMoveDown()
{
    const int row = selectedLayerRow();
    if (row < 0 || !layerModel_) {
        return;
    }
    const QString id = layerModel_->data(layerModel_->index(row, 0),
                                         maplite::qt::LayerListModel::LayerIdRole).toString();
    if (!layerModel_->moveLayerDown(row)) {
        return;
    }
    layerModel_->refresh();
    for (int r = 0; r < mapWidget_->map()->layerCount(); ++r) {
        auto layer = mapWidget_->map()->layerAt(r);
        if (layer && layer->id() == id) {
            layerView_->setCurrentIndex(layerModel_->index(r, 0));
            break;
        }
    }
    updateLayerPanelInfo();
    setStatus(QStringLiteral("已下移图层：%1").arg(id));
}

void MainWindow::onRemoveLayer()
{
    const int row = selectedLayerRow();
    if (row < 0 || !layerModel_) {
        return;
    }
    const QString id = layerModel_->data(layerModel_->index(row, 0),
                                         maplite::qt::LayerListModel::LayerIdRole).toString();
    if (id.isEmpty()) {
        return;
    }
    if (mapWidget_->map()->removeLayer(id)) {
        refreshLayerPanel();
        setStatus(QStringLiteral("已移除图层：%1").arg(id));
    }
}

void MainWindow::onClearExampleLayers()
{
    if (!mapWidget_ || !mapWidget_->map()) {
        return;
    }
    QStringList ids;
    for (const auto& layer : mapWidget_->map()->layers()) {
        if (layer && layer->id().startsWith(QStringLiteral("example-"))) {
            ids.append(layer->id());
        }
    }
    for (const QString& id : ids) {
        mapWidget_->map()->removeLayer(id);
    }
    mapWidget_->removeCustomLayerRenderer(QStringLiteral("example-overlay"));
    mapWidget_->setMagnifierEnabled(false);
    mapWidget_->setTileGridDebugEnabled(false);
    clipDemoActive_ = false;
    mapboxDemoActive_ = false;
    if (windAnimTimer_) {
        windAnimTimer_->stop();
    }
    refreshLayerPanel();
    setStatus(QStringLiteral("已清理 %1 个示例图层，并关闭放大镜与网格调试").arg(ids.size()));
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
        setStatus(QStringLiteral("底图：Thunderforest Cycle (@2x)"));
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
                setStatus(QStringLiteral("未提供 MapTiler API Key，将显示占位网格"));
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
    setStatus(QStringLiteral("底图已切换：%1").arg(baseMapCombo_->currentText()));
}

void MainWindow::onProjectionChanged(int index)
{
    const QString code = projectionCombo_->itemData(index).toString();
    mapWidget_->map()->view()->setProjection(code);
    setStatus(QStringLiteral("投影已切换：%1").arg(code));
}

void MainWindow::onLoadTerrain()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 DEM (.asc)"),
        demoAssetPath(QStringLiteral("terrain")),
        QStringLiteral("ASCII Grid (*.asc);;All (*)"));
    if (!path.isEmpty() && !mapWidget_->loadTerrainFile(path)) {
        setStatus(QStringLiteral("地形加载失败: %1").arg(path));
    }
}

void MainWindow::onLoadModel()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 3D 模型"),
        demoAssetPath(QStringLiteral("models")),
        QStringLiteral("Models (*.obj *.glb *.gltf *.fbx);;All (*)"));
    if (!path.isEmpty()) {
        mapWidget_->loadModelFile(path, mapWidget_->centerLon(), mapWidget_->centerLat());
    }
}

void MainWindow::onCursorMoved(double lon, double lat, double elev)
{
    setStatus(QStringLiteral("Lon %1  Lat %2  Elev %3 m  Zoom %4  Pitch %5°  Rot %6°  Mode %7")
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
    vectorLayer->setFilter({});
    vectorLayer->setStyleFunction({});
    vectorLayer->setMultiStyleFunction({});
    vectorLayer->setStyles({});
    vectorLayer->setCustomFeatureRenderer({});
    switch (mode) {
    case 0:
        vectorLayer->setMultiStyleFunction(combinedSymbolStyles());
        setStatus(QStringLiteral("要素符号：图标/星形/文字注记 + 虚线 + 纹理面"));
        break;
    case 1:
        vectorLayer->setMultiStyleFunction(geometricSymbolStyles());
        setStatus(QStringLiteral("要素符号：规则几何符号（星形+圆点）+ 文字注记"));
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
        setStatus(QStringLiteral("要素符号：基础点线面样式"));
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
        setStatus(QStringLiteral("浏览模式：已退出绘制，可拖拽平移地图"));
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
        setStatus(QStringLiteral("已取消当前绘制"));
    });
    mapWidget_->setCursor(Qt::CrossCursor);
    setStatus(QStringLiteral(
        "绘制模式：左键加顶点，双击/回车完成，Esc 取消；选择「浏览」或点击「退出绘制模式」退出"));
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
    setStatus(QStringLiteral("已选中要素 %1，可在左侧「要素符号与绘制」中修改符号样式").arg(id));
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
        setStatus(QStringLiteral("已修改要素 %1 的符号样式").arg(id));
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
        setStatus(QStringLiteral("请先点击选择一个要素"));
        return;
    }
    const QString id = selectedFeature_->id();
    mapWidget_->demoVectorSource()->clearFeatureStyle(id);
    setStatus(QStringLiteral("已恢复要素 %1 的图层默认样式").arg(id));
    mapWidget_->update();
}
