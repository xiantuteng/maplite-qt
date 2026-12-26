#include "DemoAssets.h"
#include "MainWindow.h"

#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/VectorSource.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <memory>

namespace {

struct StyleEditBackup {
    QString featureId;
    bool hadStyles = false;
    maplite::style::StyleList styles;
    QString originalName;
};

struct StyleEditorState {
    int symbolIndex = 0;
    QColor color = QColor(229, 57, 53);
    float size = 12.0f;
    int opacityPct = 100;
    int dashMode = 0; // 0=实线, 1=虚线, 2=点划线
    int rotationDeg = 0;
    QString labelText;
    int fontSize = 12;
};

maplite::style::StyleList buildCustomEditedStyles(
    maplite::GeometryType geomType,
    const StyleEditorState& state)
{
    using namespace maplite;
    style::StyleList styles;
    const float alphaRatio = std::clamp(state.opacityPct / 100.0f, 0.05f, 1.0f);
    QColor strokeColor = state.color;
    strokeColor.setAlphaF(alphaRatio);
    QColor fillColor = state.color;
    fillColor.setAlphaF(std::min(1.0f, alphaRatio * 0.45f));

    QVector<float> dash;
    if (state.dashMode == 1) {
        dash = {10.0f, 6.0f};
    } else if (state.dashMode == 2) {
        dash = {12.0f, 5.0f, 3.0f, 5.0f};
    }

    const double labelOffset = -(static_cast<double>(state.size) + 12.0);
    const double rotRad = static_cast<double>(state.rotationDeg) * 3.14159265358979323846 / 180.0;

    switch (geomType) {
    case GeometryType::Point:
    case GeometryType::MultiPoint: {
        style::Style sym;
        sym.fill.reset();
        sym.stroke.reset();
        if (state.symbolIndex == 9) {
            style::IconStyle icon;
            icon.src = demoAssetPath(QStringLiteral("vector/marker_pin.png"));
            icon.scale = std::max(0.25f, state.size / 20.0f);
            icon.anchor = QPointF(0.5, 1.0);
            icon.color = state.color;
            icon.opacity = alphaRatio;
            icon.rotation = rotRad;
            sym.icon = icon;
        } else if (state.symbolIndex == 0) {
            style::CircleStyle c;
            c.radius = state.size;
            c.fill = style::Fill{strokeColor};
            c.stroke = style::Stroke{QColor(255, 255, 255, qRound(240 * alphaRatio)), 2.0f, dash};
            c.opacity = alphaRatio;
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
            const int idx = std::clamp(state.symbolIndex - 1, 0, 7);
            style::RegularShapeStyle rs;
            rs.shape = kShapes[idx];
            rs.radius = state.size;
            if (rs.shape == style::RegularShapeType::Star) {
                rs.radius2 = state.size * 0.42f;
            }
            rs.fill = style::Fill{strokeColor};
            rs.stroke = style::Stroke{QColor(255, 255, 255, qRound(240 * alphaRatio)), 1.8f, dash};
            rs.rotation = static_cast<float>(rotRad);
            rs.opacity = alphaRatio;
            sym.regularShape = rs;
        }
        styles.append(sym);
        break;
    }
    case GeometryType::LineString:
    case GeometryType::MultiLineString: {
        style::Style line;
        line.fill.reset();
        style::Stroke st;
        st.color = strokeColor;
        st.width = std::max(1.5f, state.size * 0.32f);
        st.lineDash = dash;
        st.lineCap = Qt::RoundCap;
        st.lineJoin = Qt::RoundJoin;
        line.stroke = st;
        styles.append(line);
        break;
    }
    case GeometryType::Polygon:
    case GeometryType::MultiPolygon:
    case GeometryType::Circle: {
        style::Style area;
        area.fill = style::Fill{fillColor};
        style::Stroke outline;
        outline.color = strokeColor.darker(125);
        outline.width = std::max(1.5f, state.size * 0.24f);
        outline.lineDash = dash;
        outline.lineCap = Qt::RoundCap;
        outline.lineJoin = Qt::RoundJoin;
        area.stroke = outline;
        styles.append(area);
        break;
    }
    default:
        break;
    }

    if (!state.labelText.trimmed().isEmpty()) {
        style::Style lbl;
        lbl.fill.reset();
        lbl.stroke.reset();
        style::TextStyle t;
        t.text = state.labelText.trimmed();
        t.fontSize = static_cast<float>(std::clamp(state.fontSize, 8, 36));
        t.bold = true;
        t.fill = style::Fill{QColor(22, 42, 72, qRound(255 * alphaRatio))};
        style::Stroke halo;
        halo.color = QColor(255, 255, 255, qRound(235 * alphaRatio));
        halo.width = 3.0f;
        t.stroke = halo;
        t.textAlign = style::TextAlign::Center;
        t.textBaseline = style::TextBaseline::Middle;
        const bool isLine = (geomType == GeometryType::LineString
                             || geomType == GeometryType::MultiLineString);
        const bool isPoint = (geomType == GeometryType::Point
                              || geomType == GeometryType::MultiPoint);
        t.placement = isLine ? style::TextPlacement::LineString : style::TextPlacement::Point;
        t.offsetY = isPoint ? labelOffset : 0.0;
        lbl.text = t;
        styles.append(lbl);
    }
    return styles;
}

void saveStyleBackup(QVector<StyleEditBackup>* backups,
                     const std::shared_ptr<maplite::Feature>& feature)
{
    if (!backups || !feature) {
        return;
    }
    for (const auto& b : *backups) {
        if (b.featureId == feature->id()) {
            return;
        }
    }
    StyleEditBackup b;
    b.featureId = feature->id();
    b.originalName = feature->property(QStringLiteral("name")).toString();
    if (feature->styles()) {
        b.hadStyles = true;
        b.styles = *feature->styles();
    }
    backups->append(b);
}

void restoreStyleBackups(maplite::source::VectorSource* src,
                         QVector<StyleEditBackup>* backups)
{
    if (!src || !backups) {
        return;
    }
    for (const auto& b : *backups) {
        auto f = src->featureById(b.featureId);
        if (!f) {
            continue;
        }
        f->properties().insert(QStringLiteral("name"), b.originalName);
        if (b.hadStyles) {
            src->setFeatureStyles(b.featureId, b.styles);
        } else {
            src->clearFeatureStyle(b.featureId);
        }
    }
    backups->clear();
}

} // namespace

void MainWindow::addSectionDemos()
{
    addViewDemos();
    addLayerDemos();
    addSourceDemos();
    addRasterDemos();
    addDataDemos();
    addStyleDemos();
    addSymbolDrawSection();
    addInteractionDemos();
    addControlDemos();
    addExportDemos();
    add3DDemos();
}

void MainWindow::addSymbolDrawSection()
{
    DemoSection* s = addSection(QStringLiteral("要素符号与绘制"));

    auto makeFieldLabel = [this](const QString& text) {
        auto* label = new QLabel(text, this);
        label->setObjectName(QStringLiteral("fieldLabel"));
        return label;
    };

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);

    symbolCombo_ = new QComboBox(this);
    symbolCombo_->addItem(QStringLiteral("综合符号"), 0);
    symbolCombo_->addItem(QStringLiteral("几何符号"), 1);
    symbolCombo_->addItem(QStringLiteral("基础样式"), 2);
    symbolCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    grid->addWidget(makeFieldLabel(QStringLiteral("要素符号")), 0, 0);
    grid->addWidget(symbolCombo_, 0, 1);
    connect(symbolCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onSymbolModeChanged);

    drawCombo_ = new QComboBox(this);
    drawCombo_->addItem(QStringLiteral("浏览"), -1);
    drawCombo_->addItem(QStringLiteral("绘制点"), static_cast<int>(maplite::DrawType::Point));
    drawCombo_->addItem(QStringLiteral("绘制线"), static_cast<int>(maplite::DrawType::LineString));
    drawCombo_->addItem(QStringLiteral("绘制面"), static_cast<int>(maplite::DrawType::Polygon));
    drawCombo_->addItem(QStringLiteral("绘制圆"), static_cast<int>(maplite::DrawType::Circle));
    drawCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    grid->addWidget(makeFieldLabel(QStringLiteral("绘制模式")), 1, 0);
    grid->addWidget(drawCombo_, 1, 1);
    connect(drawCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onDrawModeChanged);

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
    editSymbolCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    grid->addWidget(makeFieldLabel(QStringLiteral("编辑符号")), 2, 0);
    grid->addWidget(editSymbolCombo_, 2, 1);

    editColorCombo_ = new QComboBox(this);
    editColorCombo_->addItem(QStringLiteral("红"), QColor(229, 57, 53));
    editColorCombo_->addItem(QStringLiteral("蓝"), QColor(30, 136, 229));
    editColorCombo_->addItem(QStringLiteral("绿"), QColor(67, 160, 71));
    editColorCombo_->addItem(QStringLiteral("橙"), QColor(251, 140, 0));
    editColorCombo_->addItem(QStringLiteral("紫"), QColor(142, 36, 170));
    editColorCombo_->addItem(QStringLiteral("青"), QColor(0, 172, 193));
    editColorCombo_->addItem(QStringLiteral("金"), QColor(251, 192, 45));
    editColorCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    grid->addWidget(makeFieldLabel(QStringLiteral("编辑颜色")), 3, 0);
    grid->addWidget(editColorCombo_, 3, 1);

    editSizeCombo_ = new QComboBox(this);
    editSizeCombo_->addItem(QStringLiteral("小 (8px)"), 8.0);
    editSizeCombo_->addItem(QStringLiteral("中 (12px)"), 12.0);
    editSizeCombo_->addItem(QStringLiteral("大 (16px)"), 16.0);
    editSizeCombo_->setCurrentIndex(1);
    editSizeCombo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    grid->addWidget(makeFieldLabel(QStringLiteral("编辑尺寸")), 4, 0);
    grid->addWidget(editSizeCombo_, 4, 1);

    s->layout->addLayout(grid);

    auto addHint = [this, s](const QString& text) {
        auto* hint = new QLabel(text, this);
        hint->setObjectName(QStringLiteral("panelHint"));
        hint->setWordWrap(true);
        s->layout->addWidget(hint);
        return hint;
    };
    addHint(QStringLiteral(
        "符号用法：切换「要素符号」立即应用到矢量图层；单击地图要素后可调整「编辑符号/颜色/尺寸」修改其单独样式。"));
    addHint(QStringLiteral(
        "绘制用法：选择点/线/面/圆后在地图上左键落点，双击或回车完成，Esc 取消当前草图；"
        "选择「浏览」或点击下方「退出绘制模式」可退出绘制。"));

    selectedFeatureLabel_ = new QLabel(QStringLiteral("选中: 无"), this);
    selectedFeatureLabel_->setObjectName(QStringLiteral("panelHint"));
    selectedFeatureLabel_->setWordWrap(true);
    s->layout->addWidget(selectedFeatureLabel_);

    connect(editSymbolCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onEditStyleChanged(); });
    connect(editColorCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onEditStyleChanged(); });
    connect(editSizeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { onEditStyleChanged(); });

    addDemoButton(s, QStringLiteral("STYLE-EDIT"), QStringLiteral("恢复默认样式"),
                  QStringLiteral("清除选中要素的单独样式覆盖，恢复图层默认符号"),
                  [this]() { onClearFeatureStyle(); },
                  QStringLiteral("先单击地图选中一个要素（选中状态显示在按钮上方），再点击本按钮；"
                                 "未选中时会提示先选择要素。"));

    auto ensureStyleTarget = [this]() -> std::shared_ptr<maplite::Feature> {
        auto* src = mapWidget_->demoVectorSource();
        if (!src) {
            return {};
        }
        if (selectedFeature_ && src->featureById(selectedFeature_->id())) {
            return selectedFeature_;
        }
        if (auto poly = src->featureById(QStringLiteral("edit-demo-poly"))) {
            selectedFeature_ = poly;
            if (selectedFeatureLabel_) {
                selectedFeatureLabel_->setText(QStringLiteral("选中: 编辑面"));
            }
            return poly;
        }
        if (!src->features().isEmpty()) {
            selectedFeature_ = src->features().first();
            const QString name = selectedFeature_->property(QStringLiteral("name")).toString();
            if (selectedFeatureLabel_) {
                selectedFeatureLabel_->setText(
                    QStringLiteral("选中: %1").arg(name.isEmpty() ? selectedFeature_->id() : name));
            }
            return selectedFeature_;
        }
        return {};
    };

    // STYLE-LINE 线型与描边循环修改
    auto dashStep = std::make_shared<int>(0);
    auto lineBackups = std::make_shared<QVector<StyleEditBackup>>();
    addDemoButton(s, QStringLiteral("STYLE-LINE"), QStringLiteral("线型与描边修改（实线/虚线/点划线）"),
                  QStringLiteral("循环切换选中要素的描边线型与线宽"),
                  [this, ensureStyleTarget, dashStep, lineBackups]() {
                      auto feat = ensureStyleTarget();
                      auto* src = mapWidget_->demoVectorSource();
                      if (!feat || !feat->geometry() || !src) {
                          setStatus(QStringLiteral("STYLE-LINE: 请先选择一个要素"));
                          return;
                      }
                      saveStyleBackup(lineBackups.get(), feat);
                      const int mode = (*dashStep) % 3;
                      *dashStep = mode + 1;
                      static const char* kNames[] = {"实线", "虚线", "点划线"};
                      static const float kWidths[] = {8.0f, 12.0f, 16.0f};
                      StyleEditorState st;
                      st.symbolIndex = editSymbolIndex();
                      st.color = editColor();
                      st.size = kWidths[mode];
                      st.dashMode = mode;
                      st.labelText = feat->property(QStringLiteral("name")).toString();
                      src->setFeatureStyles(
                          feat->id(), buildCustomEditedStyles(feat->geometry()->type(), st));
                      setStatus(QStringLiteral("STYLE-LINE: 已将要素「%1」描边切换为 %2")
                                    .arg(feat->id(), QString::fromUtf8(kNames[mode])));
                      mapWidget_->update();
                  },
                  QStringLiteral("每次点击在「实线 / 虚线 / 点划线」及对应线宽间循环切换选中要素样式；"
                                 "退出演示恢复原样式。"),
                  [this, lineBackups]() {
                      restoreStyleBackups(mapWidget_->demoVectorSource(), lineBackups.get());
                      mapWidget_->update();
                  });

    // STYLE-ALPHA 透明度循环修改
    auto alphaStep = std::make_shared<int>(0);
    auto alphaBackups = std::make_shared<QVector<StyleEditBackup>>();
    addDemoButton(s, QStringLiteral("STYLE-ALPHA"), QStringLiteral("透明度修改（100%/60%/25%）"),
                  QStringLiteral("循环调整选中要素的填充、描边与注记透明度"),
                  [this, ensureStyleTarget, alphaStep, alphaBackups]() {
                      auto feat = ensureStyleTarget();
                      auto* src = mapWidget_->demoVectorSource();
                      if (!feat || !feat->geometry() || !src) {
                          setStatus(QStringLiteral("STYLE-ALPHA: 请先选择一个要素"));
                          return;
                      }
                      saveStyleBackup(alphaBackups.get(), feat);
                      static const int kAlphas[] = {60, 25, 100};
                      const int pct = kAlphas[(*alphaStep) % 3];
                      *alphaStep = (*alphaStep + 1) % 3;
                      StyleEditorState st;
                      st.symbolIndex = editSymbolIndex();
                      st.color = editColor();
                      st.size = editSize();
                      st.opacityPct = pct;
                      st.labelText = feat->property(QStringLiteral("name")).toString();
                      src->setFeatureStyles(
                          feat->id(), buildCustomEditedStyles(feat->geometry()->type(), st));
                      setStatus(QStringLiteral("STYLE-ALPHA: 已将要素「%1」透明度设为 %2%")
                                    .arg(feat->id())
                                    .arg(pct));
                      mapWidget_->update();
                  },
                  QStringLiteral("每次点击在 60% / 25% / 100% 间循环调整选中要素透明度；"
                                 "退出演示恢复原样式。"),
                  [this, alphaBackups]() {
                      restoreStyleBackups(mapWidget_->demoVectorSource(), alphaBackups.get());
                      mapWidget_->update();
                  });

    // STYLE-TEXT 修改注记文字
    auto textBackups = std::make_shared<QVector<StyleEditBackup>>();
    addDemoButton(s, QStringLiteral("STYLE-TEXT"), QStringLiteral("修改选中要素注记文字"),
                  QStringLiteral("弹窗修改选中要素 name 属性并即时刷新注记样式"),
                  [this, ensureStyleTarget, textBackups]() {
                      auto feat = ensureStyleTarget();
                      auto* src = mapWidget_->demoVectorSource();
                      if (!feat || !feat->geometry() || !src) {
                          setStatus(QStringLiteral("STYLE-TEXT: 请先选择一个要素"));
                          return;
                      }
                      const QString oldName = feat->property(QStringLiteral("name")).toString();
                      bool ok = false;
                      const QString nextName = QInputDialog::getText(
                          this, QStringLiteral("修改注记文字"),
                          QStringLiteral("要素 %1 新注记：").arg(feat->id()),
                          QLineEdit::Normal, oldName, &ok);
                      if (!ok) {
                          return;
                      }
                      saveStyleBackup(textBackups.get(), feat);
                      feat->properties().insert(QStringLiteral("name"), nextName);
                      StyleEditorState st;
                      st.symbolIndex = editSymbolIndex();
                      st.color = editColor();
                      st.size = editSize();
                      st.labelText = nextName;
                      src->setFeatureStyles(
                          feat->id(), buildCustomEditedStyles(feat->geometry()->type(), st));
                      if (selectedFeatureLabel_) {
                          selectedFeatureLabel_->setText(
                              QStringLiteral("选中: %1").arg(nextName.isEmpty() ? feat->id() : nextName));
                      }
                      setStatus(QStringLiteral("STYLE-TEXT: 已更新要素「%1」注记为「%2」")
                                    .arg(feat->id(), nextName));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击弹出输入框修改选中要素的注记文字并即时刷新地图显示；"
                                 "退出演示恢复原始名称与样式。"),
                  [this, textBackups]() {
                      restoreStyleBackups(mapWidget_->demoVectorSource(), textBackups.get());
                      if (selectedFeature_ && selectedFeatureLabel_) {
                          const QString name =
                              selectedFeature_->property(QStringLiteral("name")).toString();
                          selectedFeatureLabel_->setText(
                              QStringLiteral("选中: %1")
                                  .arg(name.isEmpty() ? selectedFeature_->id() : name));
                      }
                      mapWidget_->update();
                  });

    // STYLE-DIALOG 实时样式编辑器对话框
    auto styleDlg = std::make_shared<QPointer<QDialog>>();
    auto dlgBackups = std::make_shared<QVector<StyleEditBackup>>();
    addDemoButton(s, QStringLiteral("STYLE-DIALOG"), QStringLiteral("样式编辑器（实时预览）"),
                  QStringLiteral("打开非模态对话框，实时调整选中要素的符号/颜色/尺寸/线型/透明度/旋转/注记"),
                  [this, ensureStyleTarget, styleDlg, dlgBackups]() {
                      if (*styleDlg) {
                          (*styleDlg)->raise();
                          (*styleDlg)->activateWindow();
                          return;
                      }
                      auto feat = ensureStyleTarget();
                      if (!feat || !feat->geometry()) {
                          setStatus(QStringLiteral("STYLE-DIALOG: 请先在地图上选择一个要素"));
                          return;
                      }
                      saveStyleBackup(dlgBackups.get(), feat);

                      auto state = std::make_shared<StyleEditorState>();
                      state->symbolIndex = editSymbolIndex();
                      state->color = editColor();
                      state->size = editSize();
                      state->labelText = feat->property(QStringLiteral("name")).toString();

                      auto* dlg = new QDialog(this);
                      dlg->setAttribute(Qt::WA_DeleteOnClose, true);
                      dlg->setWindowTitle(QStringLiteral("样式修改示例（实时预览）"));
                      dlg->resize(340, 340);
                      auto* root = new QVBoxLayout(dlg);
                      auto* targetLbl = new QLabel(
                          QStringLiteral("当前要素：%1").arg(feat->id()), dlg);
                      root->addWidget(targetLbl);

                      auto* form = new QGridLayout();
                      form->setHorizontalSpacing(8);
                      form->setVerticalSpacing(6);
                      int row = 0;

                      auto* shapeCombo = new QComboBox(dlg);
                      shapeCombo->addItems({QStringLiteral("圆形"), QStringLiteral("方形"),
                                            QStringLiteral("三角形"), QStringLiteral("菱形"),
                                            QStringLiteral("五边形"), QStringLiteral("六边形"),
                                            QStringLiteral("星形"), QStringLiteral("十字"),
                                            QStringLiteral("X"), QStringLiteral("图标")});
                      shapeCombo->setCurrentIndex(state->symbolIndex);
                      form->addWidget(new QLabel(QStringLiteral("点符号"), dlg), row, 0);
                      form->addWidget(shapeCombo, row++, 1);

                      auto* colorBtn = new QPushButton(QStringLiteral("选择颜色…"), dlg);
                      colorBtn->setStyleSheet(
                          QStringLiteral("background:%1;color:#ffffff;font-weight:700;padding:4px;")
                              .arg(state->color.name()));
                      form->addWidget(new QLabel(QStringLiteral("主颜色"), dlg), row, 0);
                      form->addWidget(colorBtn, row++, 1);

                      auto* sizeSlider = new QSlider(Qt::Horizontal, dlg);
                      sizeSlider->setRange(4, 32);
                      sizeSlider->setValue(qRound(state->size));
                      auto* sizeLbl = new QLabel(QStringLiteral("%1 px").arg(qRound(state->size)), dlg);
                      auto* sizeRow = new QHBoxLayout();
                      sizeRow->addWidget(sizeSlider, 1);
                      sizeRow->addWidget(sizeLbl);
                      form->addWidget(new QLabel(QStringLiteral("尺寸/线宽"), dlg), row, 0);
                      form->addLayout(sizeRow, row++, 1);

                      auto* alphaSlider = new QSlider(Qt::Horizontal, dlg);
                      alphaSlider->setRange(10, 100);
                      alphaSlider->setValue(100);
                      auto* alphaLbl = new QLabel(QStringLiteral("100%"), dlg);
                      auto* alphaRow = new QHBoxLayout();
                      alphaRow->addWidget(alphaSlider, 1);
                      alphaRow->addWidget(alphaLbl);
                      form->addWidget(new QLabel(QStringLiteral("透明度"), dlg), row, 0);
                      form->addLayout(alphaRow, row++, 1);

                      auto* dashCombo = new QComboBox(dlg);
                      dashCombo->addItems({QStringLiteral("实线"), QStringLiteral("虚线"),
                                           QStringLiteral("点划线")});
                      form->addWidget(new QLabel(QStringLiteral("描边线型"), dlg), row, 0);
                      form->addWidget(dashCombo, row++, 1);

                      auto* rotSlider = new QSlider(Qt::Horizontal, dlg);
                      rotSlider->setRange(0, 360);
                      rotSlider->setValue(0);
                      auto* rotLbl = new QLabel(QStringLiteral("0°"), dlg);
                      auto* rotRow = new QHBoxLayout();
                      rotRow->addWidget(rotSlider, 1);
                      rotRow->addWidget(rotLbl);
                      form->addWidget(new QLabel(QStringLiteral("符号旋转"), dlg), row, 0);
                      form->addLayout(rotRow, row++, 1);

                      auto* labelEdit = new QLineEdit(state->labelText, dlg);
                      form->addWidget(new QLabel(QStringLiteral("注记文字"), dlg), row, 0);
                      form->addWidget(labelEdit, row++, 1);

                      auto* fontSpin = new QSpinBox(dlg);
                      fontSpin->setRange(9, 28);
                      fontSpin->setValue(12);
                      form->addWidget(new QLabel(QStringLiteral("注记字号"), dlg), row, 0);
                      form->addWidget(fontSpin, row++, 1);

                      root->addLayout(form);

                      auto* btnRow = new QHBoxLayout();
                      auto* resetBtn = new QPushButton(QStringLiteral("恢复默认样式"), dlg);
                      auto* closeBtn = new QPushButton(QStringLiteral("关闭"), dlg);
                      btnRow->addWidget(resetBtn);
                      btnRow->addStretch(1);
                      btnRow->addWidget(closeBtn);
                      root->addLayout(btnRow);

                      auto applyLive = [this, ensureStyleTarget, targetLbl, state, dlgBackups]() {
                          auto f = ensureStyleTarget();
                          auto* src = mapWidget_->demoVectorSource();
                          if (!f || !f->geometry() || !src) {
                              return;
                          }
                          saveStyleBackup(dlgBackups.get(), f);
                          targetLbl->setText(QStringLiteral("当前要素：%1").arg(f->id()));
                          f->properties().insert(QStringLiteral("name"), state->labelText);
                          src->setFeatureStyles(
                              f->id(), buildCustomEditedStyles(f->geometry()->type(), *state));
                          if (selectedFeatureLabel_) {
                              selectedFeatureLabel_->setText(
                                  QStringLiteral("选中: %1")
                                      .arg(state->labelText.isEmpty() ? f->id() : state->labelText));
                          }
                          mapWidget_->update();
                      };

                      connect(shapeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), dlg,
                              [state, applyLive](int idx) {
                                  state->symbolIndex = idx;
                                  applyLive();
                              });
                      connect(colorBtn, &QPushButton::clicked, dlg,
                              [dlg, colorBtn, state, applyLive]() {
                                  const QColor picked = QColorDialog::getColor(
                                      state->color, dlg, QStringLiteral("选择要素颜色"));
                                  if (!picked.isValid()) {
                                      return;
                                  }
                                  state->color = picked;
                                  colorBtn->setStyleSheet(
                                      QStringLiteral(
                                          "background:%1;color:#ffffff;font-weight:700;padding:4px;")
                                          .arg(picked.name()));
                                  applyLive();
                              });
                      connect(sizeSlider, &QSlider::valueChanged, dlg,
                              [state, sizeLbl, applyLive](int v) {
                                  state->size = static_cast<float>(v);
                                  sizeLbl->setText(QStringLiteral("%1 px").arg(v));
                                  applyLive();
                              });
                      connect(alphaSlider, &QSlider::valueChanged, dlg,
                              [state, alphaLbl, applyLive](int v) {
                                  state->opacityPct = v;
                                  alphaLbl->setText(QStringLiteral("%1%").arg(v));
                                  applyLive();
                              });
                      connect(dashCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), dlg,
                              [state, applyLive](int idx) {
                                  state->dashMode = idx;
                                  applyLive();
                              });
                      connect(rotSlider, &QSlider::valueChanged, dlg,
                              [state, rotLbl, applyLive](int v) {
                                  state->rotationDeg = v;
                                  rotLbl->setText(QStringLiteral("%1°").arg(v));
                                  applyLive();
                              });
                      connect(labelEdit, &QLineEdit::textChanged, dlg,
                              [state, applyLive](const QString& txt) {
                                  state->labelText = txt;
                                  applyLive();
                              });
                      connect(fontSpin, QOverload<int>::of(&QSpinBox::valueChanged), dlg,
                              [state, applyLive](int v) {
                                  state->fontSize = v;
                                  applyLive();
                              });
                      connect(resetBtn, &QPushButton::clicked, dlg,
                              [this, ensureStyleTarget]() {
                                  if (auto f = ensureStyleTarget()) {
                                      if (auto* src = mapWidget_->demoVectorSource()) {
                                          src->clearFeatureStyle(f->id());
                                          setStatus(QStringLiteral("STYLE-DIALOG: 已恢复要素「%1」默认样式")
                                                        .arg(f->id()));
                                          mapWidget_->update();
                                      }
                                  }
                              });
                      connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::close);

                      *styleDlg = dlg;
                      dlg->show();
                      setStatus(QStringLiteral(
                          "STYLE-DIALOG: 已打开实时样式编辑器（拖动滑块/选颜色即时预览，退出演示关闭并还原）"));
                  },
                  QStringLiteral("点击打开非模态样式编辑器对话框，可实时修改选中要素的点符号形状、颜色、"
                                 "尺寸/线宽、透明度、描边线型、旋转角度、注记文字与字号；"
                                 "退出演示关闭对话框并恢复编辑前样式。"),
                  [this, styleDlg, dlgBackups]() {
                      if (*styleDlg) {
                          (*styleDlg)->close();
                          styleDlg->clear();
                      }
                      restoreStyleBackups(mapWidget_->demoVectorSource(), dlgBackups.get());
                      if (selectedFeature_ && selectedFeatureLabel_) {
                          const QString name =
                              selectedFeature_->property(QStringLiteral("name")).toString();
                          selectedFeatureLabel_->setText(
                              QStringLiteral("选中: %1")
                                  .arg(name.isEmpty() ? selectedFeature_->id() : name));
                      }
                      mapWidget_->update();
                  });
    addDemoButton(s, QStringLiteral("STYLE-DRAW"), QStringLiteral("退出绘制模式（返回浏览）"),
                  QStringLiteral("结束绘制交互并恢复鼠标平移浏览"),
                  [this]() {
                      if (drawCombo_) {
                          drawCombo_->setCurrentIndex(0);
                      } else {
                          mapWidget_->unsetCursor();
                      }
                      setStatus(QStringLiteral("STYLE-DRAW: 已退出绘制模式，恢复浏览"));
                  },
                  QStringLiteral("当「绘制模式」为绘制点/线/面/圆时点击返回「浏览」；"
                                 "也可直接在「绘制模式」下拉中选择「浏览」，Esc 仅取消当前正在绘制的草图。"));
}
