#include "MainWindow.h"

#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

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
