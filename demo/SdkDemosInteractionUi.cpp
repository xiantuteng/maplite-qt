#include "DemoAssets.h"
#include "MainWindow.h"

#include "maplite/core/Extent.h"
#include "maplite/core/Map.h"
#include "maplite/core/Overlay.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/interaction/Interaction.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/MapControls.h"
#include "maplite/qt/MapSyncGroup.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/Tiles3D/Tile3DSource.h"
#include "maplite/source/Tiles3D/Tileset.h"
#include "maplite/source/VectorSource.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QInputDialog>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLineF>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <cmath>

namespace {

/** REQ-INT-06 自定义交互示例：左键点击（位移 <= 6px）时触发回调。 */
class DemoClickInteraction : public maplite::Interaction {
public:
    explicit DemoClickInteraction(std::function<void(const QPointF&)> onClick,
                                  QObject* parent = nullptr)
        : Interaction(parent)
        , onClick_(std::move(onClick))
    {
    }

    bool handlePointerDown(const QPointF& pixel, Qt::MouseButton button,
                           Qt::KeyboardModifiers) override
    {
        if (button != Qt::LeftButton) {
            return false;
        }
        downPixel_ = pixel;
        down_ = true;
        return true;
    }

    bool handlePointerMove(const QPointF&, Qt::KeyboardModifiers) override
    {
        return down_;
    }

    bool handlePointerUp(const QPointF& pixel, Qt::MouseButton button,
                         Qt::KeyboardModifiers) override
    {
        if (button != Qt::LeftButton || !down_) {
            return false;
        }
        down_ = false;
        if (QLineF(downPixel_, pixel).length() <= 6.0 && onClick_) {
            onClick_(pixel);
        }
        return true;
    }

private:
    std::function<void(const QPointF&)> onClick_;
    QPointF downPixel_;
    bool down_ = false;
};

} // namespace

void MainWindow::addInteractionDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("交互与编辑"));

    auto removeInteractions = [this](int kind) {
        const auto interactions = mapWidget_->map()->interactions();
        for (const auto& it : interactions) {
            if (!it) {
                continue;
            }
            const bool isMeasure = dynamic_cast<MeasureInteraction*>(it.get()) != nullptr;
            const bool isHover = dynamic_cast<HoverInteraction*>(it.get()) != nullptr;
            const bool isBox = dynamic_cast<BoxSelectInteraction*>(it.get()) != nullptr;
            const bool isSelect = dynamic_cast<SelectInteraction*>(it.get()) != nullptr;
            const bool isModify = dynamic_cast<ModifyInteraction*>(it.get()) != nullptr;
            const bool isTranslate = dynamic_cast<TranslateInteraction*>(it.get()) != nullptr;
            const bool isCustom = dynamic_cast<DemoClickInteraction*>(it.get()) != nullptr;
            const int k = isMeasure ? 1
                          : isHover ? 2
                          : isBox ? 3
                          : isSelect ? 4
                          : isModify ? 5
                          : isTranslate ? 6
                          : isCustom ? 7
                          : 0;
            if (k == kind) {
                mapWidget_->map()->removeInteraction(it.get());
            }
        }
    };

    // REQ-INT-01 选择/悬停/框选
    addDemoButton(s, QStringLiteral("INT-01"), QStringLiteral("选择/悬停/框选示例"),
                  QStringLiteral("SelectInteraction + HoverInteraction + BoxSelectInteraction"),
                  [this, removeInteractions]() {
                      using namespace maplite;
                      removeInteractions(2);
                      removeInteractions(3);
                      removeInteractions(4);
                      auto select = std::make_shared<SelectInteraction>();
                      select->setTolerancePx(8.0);
                      mapWidget_->map()->addInteraction(select);
                      auto hover = std::make_shared<HoverInteraction>();
                      hover->setTolerancePx(8.0);
                      mapWidget_->map()->addInteraction(hover);
                      auto box = std::make_shared<BoxSelectInteraction>();
                      mapWidget_->map()->addInteraction(box);
                      setStatus(QStringLiteral(
                          "INT-01: 单击/Shift 加选/Ctrl 切换选择，悬停检测，拖拽框选"));
                      mapWidget_->update();
                  });

    // REQ-INT-02 编辑交互
    addDemoButton(s, QStringLiteral("INT-02"), QStringLiteral("编辑交互（顶点修改/平移/吸附）"),
                  QStringLiteral("ModifyInteraction 顶点拖拽与吸附 + TranslateInteraction 整体平移"),
                  [this, removeInteractions]() {
                      using namespace maplite;
                      removeInteractions(5);
                      removeInteractions(6);
                      auto modify = std::make_shared<ModifyInteraction>(
                          mapWidget_->demoVectorSource());
                      modify->setTolerancePx(10.0);
                      modify->setSnapSource(mapWidget_->demoVectorSource());
                      modify->setSnapTolerancePx(10.0);
                      mapWidget_->map()->addInteraction(modify);
                      auto translate = std::make_shared<TranslateInteraction>(
                          mapWidget_->demoVectorSource());
                      translate->setTolerancePx(10.0);
                      mapWidget_->map()->addInteraction(translate);
                      setStatus(QStringLiteral(
                          "INT-02: 拖拽要素顶点修改（开启吸附）；先点空白处再拖要素平移"));
                  });

    // REQ-INT-03 导航交互可配置
    {
        auto* grid = new QGridLayout();
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(4);
        auto* navLabel = new QLabel(QStringLiteral("INT-03 导航配置"), this);
        navLabel->setObjectName(QStringLiteral("fieldLabel"));
        s->layout->addWidget(navLabel);
        dragPanCheck_ = new QCheckBox(QStringLiteral("拖拽平移"), this);
        dragRotateCheck_ = new QCheckBox(QStringLiteral("拖拽旋转"), this);
        wheelZoomCheck_ = new QCheckBox(QStringLiteral("滚轮缩放"), this);
        doubleClickZoomCheck_ = new QCheckBox(QStringLiteral("双击缩放"), this);
        keyboardCheck_ = new QCheckBox(QStringLiteral("键盘导航"), this);
        inertiaCheck_ = new QCheckBox(QStringLiteral("惯性滑动"), this);
        const QVector<QPair<QCheckBox*, QString>> navChecks = {
            {dragPanCheck_, QStringLiteral("左键拖拽平移地图")},
            {dragRotateCheck_, QStringLiteral("右键/Alt 拖拽旋转地图")},
            {wheelZoomCheck_, QStringLiteral("鼠标滚轮缩放")},
            {doubleClickZoomCheck_, QStringLiteral("双击地图放大")},
            {keyboardCheck_, QStringLiteral("方向键平移、+/- 缩放")},
            {inertiaCheck_, QStringLiteral("拖拽释放后的惯性滑动")}};
        for (int i = 0; i < navChecks.size(); ++i) {
            navChecks.at(i).first->setToolTip(navChecks.at(i).second);
            grid->addWidget(navChecks.at(i).first, i / 2, i % 2);
        }
        s->layout->addLayout(grid);
        dragPanCheck_->setChecked(mapWidget_->dragPanEnabled());
        dragRotateCheck_->setChecked(mapWidget_->dragRotateEnabled());
        wheelZoomCheck_->setChecked(mapWidget_->wheelZoomEnabled());
        doubleClickZoomCheck_->setChecked(mapWidget_->doubleClickZoomEnabled());
        keyboardCheck_->setChecked(mapWidget_->keyboardPanZoomEnabled());
        inertiaCheck_->setChecked(mapWidget_->inertiaEnabled());
        connect(dragPanCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setDragPanEnabled(on);
        });
        connect(dragRotateCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setDragRotateEnabled(on);
        });
        connect(wheelZoomCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setWheelZoomEnabled(on);
        });
        connect(doubleClickZoomCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setDoubleClickZoomEnabled(on);
        });
        connect(keyboardCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setKeyboardPanZoomEnabled(on);
        });
        connect(inertiaCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setInertiaEnabled(on);
        });
    }
    addDemoButton(s, QStringLiteral("INT-03"), QStringLiteral("恢复默认导航配置"),
                  QStringLiteral("重新启用拖拽平移/旋转、滚轮缩放、双击缩放、键盘与惯性"),
                  [this]() {
                      dragPanCheck_->setChecked(true);
                      dragRotateCheck_->setChecked(true);
                      wheelZoomCheck_->setChecked(true);
                      doubleClickZoomCheck_->setChecked(true);
                      keyboardCheck_->setChecked(true);
                      inertiaCheck_->setChecked(true);
                      setStatus(QStringLiteral("INT-03: 已恢复默认导航交互配置"));
                  });

    // REQ-INT-04 拖放与设备方向/定位
    addDemoButton(s, QStringLiteral("INT-04"), QStringLiteral("定位标记与设备朝向"),
                  QStringLiteral("updateGeolocation + setDeviceOrientation；支持拖放 GeoJSON/KML/GPX/IGC/OSM/WKT"),
                  [this]() {
                      static const double headings[] = {0.0, 45.0, 90.0, 180.0};
                      const double heading = headings[orientationStep_ % 4];
                      orientationStep_ = (orientationStep_ + 1) % 4;
                      mapWidget_->updateGeolocation(mapWidget_->centerLon(),
                                                    mapWidget_->centerLat(), 15.0, heading,
                                                    true);
                      mapWidget_->setDeviceOrientation(heading);
                      setStatus(QStringLiteral(
                                    "INT-04: 已显示定位标记并设置设备朝向 %1°；可将 GeoJSON/KML/GPX/"
                                    "IGC/OSM/WKT 文件拖入地图")
                                    .arg(heading, 0, 'f', 0));
                  });
    addDemoButton(s, QStringLiteral("INT-04"), QStringLiteral("隐藏定位标记并重置朝向"),
                  QStringLiteral("隐藏 Geolocation Overlay 并恢复地图朝向"),
                  [this]() {
                      mapWidget_->updateGeolocation(0.0, 0.0, 0.0, 0.0, false);
                      mapWidget_->setDeviceOrientation(0.0);
                      setStatus(QStringLiteral("INT-04: 已隐藏定位标记并重置设备朝向"));
                  });

    // REQ-INT-05 测量交互
    addDemoButton(s, QStringLiteral("INT-05"), QStringLiteral("测量交互（距离）"),
                  QStringLiteral("MeasureInteraction 大地测距；单击加点、双击/回车完成、Esc 取消"),
                  [this, removeInteractions]() {
                      using namespace maplite;
                      removeInteractions(1);
                      auto measure = std::make_shared<MeasureInteraction>();
                      measure->setMode(MeasureMode::Distance);
                      measure->setGeodesic(true);
                      measure->setTargetSource(mapWidget_->demoVectorSource());
                      connect(measure.get(), &MeasureInteraction::measureFinished, this,
                              [this](double, const QString&, const QString& text) {
                                  setStatus(QStringLiteral("INT-05 测距结果：%1").arg(text));
                              });
                      mapWidget_->map()->addInteraction(measure);
                      setStatus(QStringLiteral(
                          "INT-05: 单击地图加点测距，双击或回车完成，Esc 取消"));
                  });
    addDemoButton(s, QStringLiteral("INT-05"), QStringLiteral("测量交互（面积）"),
                  QStringLiteral("MeasureInteraction 大地面积测量，结果写入目标矢量源"),
                  [this, removeInteractions]() {
                      using namespace maplite;
                      removeInteractions(1);
                      auto measure = std::make_shared<MeasureInteraction>();
                      measure->setMode(MeasureMode::Area);
                      measure->setGeodesic(true);
                      measure->setTargetSource(mapWidget_->demoVectorSource());
                      connect(measure.get(), &MeasureInteraction::measureFinished, this,
                              [this](double, const QString&, const QString& text) {
                                  setStatus(QStringLiteral("INT-05 面积结果：%1").arg(text));
                              });
                      mapWidget_->map()->addInteraction(measure);
                      setStatus(QStringLiteral(
                          "INT-05: 单击地图加点测面积，双击或回车完成，Esc 取消"));
                  });

    // REQ-INT-06 自定义命中测试
    addDemoButton(s, QStringLiteral("INT-06"), QStringLiteral("自定义命中测试"),
                  QStringLiteral("VectorLayer::setCustomHitTest 自定义点要素命中容差策略（可切换）"),
                  [this]() {
                      using namespace maplite;
                      auto lyr = std::dynamic_pointer_cast<layer::VectorLayer>(
                          mapWidget_->map()->layerById(QStringLiteral("vectors")));
                      if (!lyr) {
                          return;
                      }
                      if (customHitActive_) {
                          lyr->setCustomHitTest({});
                          customHitActive_ = false;
                          setStatus(QStringLiteral("INT-06: 已恢复默认命中测试"));
                      } else {
                          lyr->setCustomHitTest(
                              [](const Feature& f, const Coordinate& coord, double tol) {
                                  if (!f.geometry()) {
                                      return false;
                                  }
                                  const GeometryType t = f.geometry()->type();
                                  if (t != GeometryType::Point
                                      && t != GeometryType::MultiPoint) {
                                      return false;
                                  }
                                  const Coordinate cp = f.geometry()->closestPoint(coord);
                                  return cp.distance2D(coord) <= tol * 3.0;
                              });
                          customHitActive_ = true;
                          setStatus(QStringLiteral(
                              "INT-06: 已启用自定义命中测试（点要素按 3 倍容差命中，其他几何暂不命中）"));
                      }
                      mapWidget_->update();
                  });

    // REQ-INT-06 自定义交互
    addDemoButton(s, QStringLiteral("INT-06"), QStringLiteral("自定义交互（点击捕获）"),
                  QStringLiteral("继承 Interaction 实现 DemoClickInteraction，单击时弹出坐标浮层"),
                  [this, removeInteractions]() {
                      using namespace maplite;
                      bool hasCustom = false;
                      const auto interactions = mapWidget_->map()->interactions();
                      for (const auto& it : interactions) {
                          if (dynamic_cast<DemoClickInteraction*>(it.get())) {
                              hasCustom = true;
                              break;
                          }
                      }
                      removeInteractions(7);
                      if (hasCustom) {
                          setStatus(QStringLiteral("INT-06: 已移除自定义交互"));
                          return;
                      }
                      auto custom = std::make_shared<DemoClickInteraction>(
                          [this](const QPointF& pixel) {
                              auto* map = mapWidget_->map();
                              const Coordinate mapCoord = map->getCoordinateFromPixel(pixel);
                              const Coordinate ll = proj::transform(
                                  mapCoord, map->view()->projectionCode(),
                                  QStringLiteral("EPSG:4326"));
                              auto* label = new QLabel(
                                  QStringLiteral("自定义交互捕获点击\n%1, %2")
                                      .arg(ll.x, 0, 'f', 5)
                                      .arg(ll.y, 0, 'f', 5),
                                  mapWidget_);
                              label->setStyleSheet(QStringLiteral(
                                  "QLabel{background:#ffffff;border:1px solid #0ea5e9;"
                                  "border-radius:6px;padding:6px 8px;color:#0f172a;}"));
                              label->adjustSize();
                              mapWidget_->showOverlayPopup(
                                  QStringLiteral("example-custom-click"), label, mapCoord,
                                  OverlayPositioning::BottomCenter, QPointF(0.0, -14.0));
                              setStatus(QStringLiteral("INT-06: 自定义交互捕获点击 (%1, %2)")
                                            .arg(ll.x, 0, 'f', 5)
                                            .arg(ll.y, 0, 'f', 5));
                          });
                      mapWidget_->map()->addInteraction(custom);
                      setStatus(QStringLiteral(
                          "INT-06: 已添加自定义交互（DemoClickInteraction），单击地图任意位置触发"));
                  });
}

void MainWindow::addControlDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("控件与浮层"));

    // REQ-UI-01 控件宿主
    addDemoButton(s, QStringLiteral("UI-01"), QStringLiteral("控件宿主与缩放滑块"),
                  QStringLiteral("addZoomSliderControl + setScaleLineEnabled + addControlWidget 自定义按钮"),
                  [this]() {
                      using namespace maplite;
                      if (!mapWidget_->zoomSliderWidget()) {
                          mapWidget_->addZoomSliderControl(ControlPosition::BottomRight,
                                                           Qt::Horizontal, true);
                      }
                      if (!mapWidget_->scaleLineWidget()) {
                          mapWidget_->setScaleLineEnabled(true);
                      }
                      if (scaleCheck_) {
                          const QSignalBlocker blocker(scaleCheck_);
                          scaleCheck_->setChecked(true);
                      }
                      if (!mapWidget_->controlWidget(QStringLiteral("example-btn"))) {
                          auto* btn = new QPushButton(QStringLiteral("示例按钮"), mapWidget_);
                          btn->setToolTip(QStringLiteral("自定义控件示例"));
                          mapWidget_->addControlWidget(btn, ControlPosition::TopRight,
                                                       QStringLiteral("example-btn"));
                      }
                      setStatus(QStringLiteral(
                          "UI-01: 已显示缩放滑块、比例尺与自定义按钮控件"));
                  });

    addDemoButton(s, QStringLiteral("UI-01"), QStringLiteral("移除内置控件"),
                  QStringLiteral("removeControlWidget / removeZoomSliderControl / removeScaleLineControl"),
                  [this]() {
                      using namespace maplite;
                      if (mapWidget_->zoomSliderWidget()) {
                          mapWidget_->removeZoomSliderControl();
                      }
                      if (mapWidget_->scaleLineWidget()) {
                          mapWidget_->removeScaleLineControl();
                      }
                      if (scaleCheck_) {
                          const QSignalBlocker blocker(scaleCheck_);
                          scaleCheck_->setChecked(false);
                      }
                      const QStringList ids = {
                          QStringLiteral("example-btn"),
                          QStringLiteral("rotate-control"),
                          QStringLiteral("mouse-position-control"),
                          QStringLiteral("attribution-control"),
                          QStringLiteral("legend-control"),
                          QStringLiteral("overview-map-control"),
                          QStringLiteral("fullscreen-control")};
                      int removed = 0;
                      for (const QString& id : ids) {
                          if (QWidget* w = mapWidget_->controlWidget(id)) {
                              if (mapWidget_->removeControlWidget(w)) {
                                  ++removed;
                              }
                          }
                      }
                      setStatus(QStringLiteral(
                                    "UI-01: 已移除缩放滑块、比例尺与 %1 个内置/自定义控件")
                                    .arg(removed));
                  });

    // REQ-UI-02 内置控件集
    addDemoButton(s, QStringLiteral("UI-02"),
                  QStringLiteral("内置控件集（旋转/坐标/版权/图例/鹰眼/全屏）"),
                  QStringLiteral("addRotateControl + MousePosition + Attribution + Legend + OverviewMap + Fullscreen"),
                  [this]() {
                      using namespace maplite;
                      if (!mapWidget_->controlWidget(QStringLiteral("rotate-control"))) {
                          mapWidget_->addRotateControl();
                      }
                      if (!mapWidget_->controlWidget(QStringLiteral("mouse-position-control"))) {
                          mapWidget_->addMousePositionControl();
                      }
                      if (!mapWidget_->controlWidget(QStringLiteral("attribution-control"))) {
                          auto* attr = mapWidget_->addAttributionControl();
                          if (attr) {
                              attr->addAttribution(QStringLiteral("示例数据 © MapLiteQt"));
                              attr->setAutoCollapse(true);
                          }
                      }
                      if (!mapWidget_->controlWidget(QStringLiteral("overview-map-control"))) {
                          if (auto* overview = mapWidget_->addOverviewMapControl(
                                  ControlPosition::TopLeft)) {
                              overview->setCustomLayer(QStringLiteral("MapLiteQt Demo"));
                          }
                      }
                      if (!mapWidget_->controlWidget(QStringLiteral("legend-control"))) {
                          auto* legend = mapWidget_->addLegendControl(
                              ControlPosition::BottomLeft);
                          if (legend) {
                              legend->setTitle(QStringLiteral("图例"));
                              legend->setEntries(
                                  {{QColor(255, 99, 71), QStringLiteral("示例面")},
                                   {QColor(33, 150, 243), QStringLiteral("水系")}});
                          }
                      }
                      if (!mapWidget_->controlWidget(QStringLiteral("fullscreen-control"))) {
                          mapWidget_->addFullscreenControl();
                      }
                      setStatus(QStringLiteral(
                          "UI-02: 已显示旋转、鼠标坐标、版权、鹰眼、图例与全屏控件"));
                  });

    addDemoButton(s, QStringLiteral("UI-02"), QStringLiteral("全屏切换"),
                  QStringLiteral("toggleFullScreen / isMapFullScreen 切换全屏"),
                  [this]() {
                      mapWidget_->toggleFullScreen();
                      setStatus(mapWidget_->isMapFullScreen()
                                    ? QStringLiteral("UI-02: 已进入全屏")
                                    : QStringLiteral("UI-02: 已退出全屏"));
                  });

    // REQ-UI-03 Overlay 浮层
    addDemoButton(s, QStringLiteral("UI-03"), QStringLiteral("浮层宿主（弹窗/悬停提示）"),
                  QStringLiteral("showOverlayPopup 地理坐标锚定弹窗 + showOverlayTooltip 自动隐藏提示"),
                  [this]() {
                      using namespace maplite;
                      const Coordinate pos = proj::fromLonLat(mapWidget_->centerLon(),
                                                              mapWidget_->centerLat());
                      auto* label = new QLabel(
                          QStringLiteral("示例弹窗：地理坐标锚定浮层"), mapWidget_);
                      label->setStyleSheet(QStringLiteral(
                          "QLabel{background:white;border:1px solid #607d8b;border-radius:6px;"
                          "padding:8px 10px;color:#263238;}"));
                      label->adjustSize();
                      mapWidget_->showOverlayPopup(QStringLiteral("example-popup"), label, pos,
                                                   OverlayPositioning::BottomCenter,
                                                   QPointF(0.0, -18.0));
                      mapWidget_->showOverlayTooltip(
                          QStringLiteral("example-tip"),
                          QStringLiteral("悬停提示示例（3 秒后自动隐藏）"), pos, 3000);
                      setStatus(QStringLiteral("UI-03: 已显示坐标锚定弹窗与自动隐藏提示"));
                  });

    addDemoButton(s, QStringLiteral("UI-03"), QStringLiteral("清除所有浮层"),
                  QStringLiteral("removeOverlayWidget 移除当前全部 Overlay 浮层"),
                  [this]() {
                      const QStringList ids = mapWidget_->overlayWidgetIds();
                      for (const QString& id : ids) {
                          mapWidget_->removeOverlayWidget(id);
                      }
                      mapWidget_->updateGeolocation(0.0, 0.0, 0.0, 0.0, false);
                      setStatus(QStringLiteral("UI-03: 已清除 %1 个浮层").arg(ids.size()));
                  });

    // REQ-UI-04 多图联动
    addDemoButton(s, QStringLiteral("UI-04"), QStringLiteral("双图联动示例"),
                  QStringLiteral("MapSyncGroup 同步主图与副图 center/zoom/rotation/pitch/mode/projection"),
                  [this]() {
                      using namespace maplite;
                      auto* dlg = new QDialog(this);
                      dlg->setAttribute(Qt::WA_DeleteOnClose, true);
                      dlg->setWindowTitle(QStringLiteral("UI-04 双图联动（同步视图）"));
                      dlg->resize(520, 380);
                      auto* layout = new QVBoxLayout(dlg);
                      auto* second = new qt::MapWidget(dlg);
                      layout->addWidget(second);
                      second->setBaseMapPreset(
                          static_cast<int>(source::BaseMapPreset::OfflineGrid));
                      auto* group = new qt::MapSyncGroup(dlg);
                      group->addMap(mapWidget_);
                      group->addMap(second);
                      dlg->show();
                      setStatus(QStringLiteral(
                          "UI-04: 已打开联动副图，拖动/缩放主图将同步副图"));
                  });

    // REQ-UI-05 无障碍
    addDemoButton(s, QStringLiteral("UI-05"), QStringLiteral("无障碍摘要播报"),
                  QStringLiteral("accessibleSummary 输出视图/图层/要素摘要，供读屏播报"),
                  [this]() {
                      setStatus(QStringLiteral("UI-05: %1").arg(mapWidget_->accessibleSummary()));
                  });
}

void MainWindow::addExportDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("导出与状态"));

    // REQ-EXP-01 导出图片 / PDF
    addDemoButton(s, QStringLiteral("EXP-01"),
                  QStringLiteral("导出图片/PDF与按比例尺出图"),
                  QStringLiteral("exportImage(2x) + exportPdf(A4) 输出到临时目录"),
                  [this]() {
                      const QString base = QDir(QDir::tempPath())
                                               .filePath(QStringLiteral("maplite_demo_%1")
                                                             .arg(QDateTime::currentDateTime()
                                                                      .toString(
                                                                          QStringLiteral("HHmmss"))));
                      const QString png = base + QStringLiteral(".png");
                      const QString pdf = base + QStringLiteral(".pdf");
                      const bool okPng = mapWidget_->exportImage(png, QSize(), 2.0, false);
                      const bool okPdf = mapWidget_->exportPdf(pdf, QSizeF(210.0, 297.0));
                      setStatus(QStringLiteral("EXP-01: PNG(%1) %2 ; PDF(%3) %4")
                                    .arg(okPng ? QStringLiteral("成功")
                                               : QStringLiteral("失败"),
                                         png,
                                         okPdf ? QStringLiteral("成功")
                                               : QStringLiteral("失败"),
                                         pdf));
                  });

    addDemoButton(s, QStringLiteral("EXP-01"), QStringLiteral("按比例尺与 DPI 出图"),
                  QStringLiteral("exportImageAtScale(1:300000 @ 96 DPI) 并按范围自动计算像素尺寸"),
                  [this]() {
                      const QString path = QDir(QDir::tempPath())
                                               .filePath(QStringLiteral("maplite_demo_scale_%1.png")
                                                             .arg(QDateTime::currentDateTime()
                                                                      .toString(
                                                                          QStringLiteral("HHmmss"))));
                      const bool ok = mapWidget_->exportImageAtScale(path, 300000.0, 96.0);
                      setStatus(QStringLiteral(
                                    "EXP-01: 按比例尺出图%1（1:300000 @96DPI，地面分辨率 %2 m/px）%3")
                                    .arg(ok ? QStringLiteral("成功")
                                            : QStringLiteral("失败"))
                                    .arg(qt::MapWidget::groundResolutionForScale(300000.0, 96.0),
                                         0, 'f', 2)
                                    .arg(path));
                  });

    // REQ-EXP-02 状态 / 书签 / 链接
    addDemoButton(s, QStringLiteral("EXP-02"), QStringLiteral("保存视角书签"),
                  QStringLiteral("addBookmark 保存当前视角为命名书签"),
                  [this]() {
                      const bool ok = mapWidget_->addBookmark(QStringLiteral("示例书签"));
                      setStatus(ok ? QStringLiteral("EXP-02: 已保存视角书签「示例书签」")
                                   : QStringLiteral("EXP-02: 书签保存失败"));
                  });
    addDemoButton(s, QStringLiteral("EXP-02"), QStringLiteral("恢复视角书签"),
                  QStringLiteral("gotoBookmark 恢复命名视角书签"),
                  [this]() {
                      const bool ok = mapWidget_->gotoBookmark(QStringLiteral("示例书签"));
                      setStatus(ok ? QStringLiteral("EXP-02: 已恢复视角书签")
                                   : QStringLiteral("EXP-02: 未找到视角书签"));
                  });
    addDemoButton(s, QStringLiteral("EXP-02"), QStringLiteral("复制视图状态链接"),
                  QStringLiteral("stateToUrlQuery + restoreFromUrlQuery 往返验证视图链接"),
                  [this]() {
                      const QString q = mapWidget_->stateToUrlQuery();
                      QApplication::clipboard()->setText(QStringLiteral("?") + q);
                      QString error;
                      const bool restored = mapWidget_->restoreFromUrlQuery(q, &error);
                      setStatus(QStringLiteral(
                                    "EXP-02: 已复制视图链接到剪贴板，URL 查询参数恢复%1")
                                    .arg(restored ? QStringLiteral("成功")
                                                  : QStringLiteral("失败: ") + error));
                  });
    addDemoButton(s, QStringLiteral("EXP-02"), QStringLiteral("状态序列化与书签文件持久化"),
                  QStringLiteral("saveState/restoreState + saveBookmarks/loadBookmarks 文件往返"),
                  [this]() {
                      const QJsonObject state = mapWidget_->saveState();
                      mapWidget_->flyTo(10.0, 10.0, 3.0, 0.0);
                      QString error;
                      const bool restored = mapWidget_->restoreState(state, &error);
                      QTemporaryDir dir;
                      const QString path =
                          dir.path() + QStringLiteral("/bookmarks.json");
                      const bool added = mapWidget_->addBookmark(QStringLiteral("持久化书签"));
                      const bool saved = mapWidget_->saveBookmarks(path);
                      mapWidget_->removeBookmark(QStringLiteral("持久化书签"));
                      const bool loaded = mapWidget_->loadBookmarks(path, &error);
                      const bool gotoOk = loaded && mapWidget_->gotoBookmark(
                                                         QStringLiteral("持久化书签"));
                      setStatus(QStringLiteral(
                                    "EXP-02: 状态恢复%1；书签保存%2/加载%3（共 %4 个书签，跳转%5）")
                                    .arg(restored ? QStringLiteral("成功")
                                                  : QStringLiteral("失败"))
                                    .arg(saved ? QStringLiteral("成功")
                                               : QStringLiteral("失败"))
                                    .arg(loaded ? QStringLiteral("成功")
                                                : QStringLiteral("失败"))
                                    .arg(mapWidget_->bookmarks().size())
                                    .arg(gotoOk ? QStringLiteral("成功")
                                                : QStringLiteral("失败")));
                      Q_UNUSED(added);
                  });
}

void MainWindow::add3DDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("三维与地球"));

    auto resetFor3DTiles = [this]() {
        mapWidget_->setVerticalExaggeration(1.0);
        if (exagCombo_) {
            const QSignalBlocker blocker(exagCombo_);
            exagCombo_->setCurrentIndex(0);
        }
        mapWidget_->setOnlineTerrainEnabled(false);
        mapWidget_->setViewMode(ViewMode::Mode2D);
    };

    auto flyToLoadedTiles = [this]() {
        auto* poll = new QTimer(this);
        poll->setInterval(100);
        connect(poll, &QTimer::timeout, this, [this, poll]() {
            auto* src = mapWidget_->tile3DSource();
            if (!src) {
                return;
            }
            if (src->isLoaded() && src->tileset()) {
                double lon = 0.0;
                double lat = 0.0;
                double h = 0.0;
                if (source::tilesetRootCenterWgs84(*src->tileset(), lon, lat, h)) {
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
    };

    // 地形
    addDemoButton(s, QStringLiteral("3D-TERRAIN"), QStringLiteral("加载本地示例地形（DEM）"),
                  QStringLiteral("loadTerrainFile 加载 assets/terrain/demo_mountain.asc 并参与 2D/3D 渲染"),
                  [this]() {
                      const QString path =
                          demoAssetPath(QStringLiteral("terrain/demo_mountain.asc"));
                      const bool ok = mapWidget_->loadTerrainFile(path);
                      if (!ok) {
                          setStatus(QStringLiteral("3D-TERRAIN: 地形加载失败 %1").arg(path));
                      }
                  });
    addDemoButton(s, QStringLiteral("3D-TERRAIN"), QStringLiteral("选择地形文件..."),
                  QStringLiteral("文件对话框选择 DEM ASCII Grid (.asc) 加载"),
                  [this]() { onLoadTerrain(); });
    addDemoButton(s, QStringLiteral("3D-TERRAIN"), QStringLiteral("切换地形渲染模式"),
                  QStringLiteral("TerrainLayer::setRenderMode 在影像贴地/高程分层/山体阴影间切换"),
                  [this]() {
                      using namespace maplite;
                      auto terrain = mapWidget_->map()->terrainLayer();
                      if (!terrain || !terrain->terrainSource()
                          || !terrain->terrainSource()->isValid()) {
                          setStatus(QStringLiteral(
                              "3D-TERRAIN: 尚未加载有效地形，请先加载地形或勾选在线高程"));
                          return;
                      }
                      QString name;
                      switch (terrain->renderMode()) {
                      case TerrainRenderMode::ImageryDrape:
                          terrain->setRenderMode(TerrainRenderMode::Hypsometric);
                          name = QStringLiteral("高程分层设色");
                          break;
                      case TerrainRenderMode::Hypsometric:
                          terrain->setRenderMode(TerrainRenderMode::Hillshade);
                          name = QStringLiteral("山体阴影");
                          break;
                      default:
                          terrain->setRenderMode(TerrainRenderMode::ImageryDrape);
                          name = QStringLiteral("影像贴地");
                          break;
                      }
                      mapWidget_->update();
                      setStatus(QStringLiteral("3D-TERRAIN: 地形渲染模式切换为 %1").arg(name));
                  });

    // 模型
    addDemoButton(s, QStringLiteral("3D-MODEL"), QStringLiteral("加载示例三维模型"),
                  QStringLiteral("loadModelFile 加载地标塔 OBJ 模型并贴合地形"),
                  [this]() {
                      const bool ok = mapWidget_->loadModelFile(
                          demoAssetPath(QStringLiteral("models/landmark_tower.obj")),
                          mapWidget_->centerLon(), mapWidget_->centerLat());
                      if (!ok) {
                          setStatus(QStringLiteral("3D-MODEL: 模型加载失败"));
                      }
                  });
    addDemoButton(s, QStringLiteral("3D-MODEL"), QStringLiteral("选择三维模型..."),
                  QStringLiteral("文件对话框选择 OBJ/GLB/glTF/FBX 模型加载"),
                  [this]() { onLoadModel(); });

    // 3D Tiles
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("加载本地 3D Tiles"),
                  QStringLiteral("load3DTiles 加载 assets/tiles3d/demo/tileset.json 并定位"),
                  [this, resetFor3DTiles]() {
                      mapWidget_->clear3DTiles();
                      resetFor3DTiles();
                      mapWidget_->flyTo(116.3974, 39.9093, 16.0, 45.0);
                      mapWidget_->setPitchDeg(50.0);
                      const bool ok = mapWidget_->load3DTiles(
                          demoAssetPath(QStringLiteral("tiles3d/demo/tileset.json")));
                      if (ok) {
                          setStatus(QStringLiteral(
                              "3D-TILES: 正在加载本地示例建筑 tileset.json"));
                      }
                  });
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("选择 tileset.json..."),
                  QStringLiteral("文件对话框选择本地 3D Tiles 目录或 tileset.json"),
                  [this, resetFor3DTiles, flyToLoadedTiles]() {
                      const QString path = QFileDialog::getOpenFileName(
                          this, QStringLiteral("选择 tileset.json"),
                          demoAssetPath(QStringLiteral("tiles3d/demo")),
                          QStringLiteral("3D Tiles (tileset.json *.json);;All (*)"));
                      if (path.isEmpty()) {
                          return;
                      }
                      mapWidget_->clear3DTiles();
                      resetFor3DTiles();
                      if (mapWidget_->load3DTiles(path)) {
                          flyToLoadedTiles();
                          setStatus(QStringLiteral(
                              "3D-TILES: 正在加载本地 %1").arg(path));
                      }
                  });
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("在线 3D Tiles（Cesium 示例）"),
                  QStringLiteral("加载 Cesium Sandcastle 公共示例 tileset 并自动定位"),
                  [this, resetFor3DTiles]() {
                      mapWidget_->clear3DTiles();
                      resetFor3DTiles();
                      mapWidget_->flyTo(-75.6121, 40.0425, 17.0, 45.0);
                      mapWidget_->setPitchDeg(50.0);
                      const bool ok = mapWidget_->load3DTiles(QStringLiteral(
                          "https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/"
                          "Tileset/tileset.json"));
                      setStatus(ok ? QStringLiteral("3D-TILES: 正在加载在线示例 3D Tiles…")
                                   : QStringLiteral("3D-TILES: 在线 3D Tiles 加载失败"));
                  });
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("自定义 URL 与请求头..."),
                  QStringLiteral("输入 tileset.json URL 与 Name: Value 请求头（Authorization/Cookie）"),
                  [this, resetFor3DTiles, flyToLoadedTiles]() {
                      bool ok = false;
                      const QString url = QInputDialog::getText(
                          this, QStringLiteral("加载 3D Tiles"),
                          QStringLiteral("tileset.json URL:"), QLineEdit::Normal, QString(), &ok)
                                              .trimmed();
                      if (!ok || url.isEmpty()) {
                          return;
                      }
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
                      for (const QString& rawLine :
                           headerText.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                          const int colon = rawLine.indexOf(QLatin1Char(':'));
                          if (colon > 0) {
                              headers.insert(rawLine.left(colon).trimmed(),
                                             rawLine.mid(colon + 1).trimmed());
                          }
                      }
                      mapWidget_->clear3DTiles();
                      resetFor3DTiles();
                      if (mapWidget_->load3DTiles(url, qQNaN(), qQNaN(), headers)) {
                          flyToLoadedTiles();
                          setStatus(QStringLiteral(
                              "3D-TILES: 正在加载自定义 URL（%1 个请求头）")
                                        .arg(headers.size()));
                      }
                  });
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("清除所有 3D Tiles"),
                  QStringLiteral("clear3DTiles 移除全部 3D Tiles 图层并释放数据源"),
                  [this]() {
                      mapWidget_->clear3DTiles();
                      refreshLayerPanel();
                      setStatus(QStringLiteral("3D-TILES: 已清除所有 3D Tiles 图层"));
                  });

    // 星空 / 星系
    {
        auto* grid = new QGridLayout();
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(4);
        starFieldCheck_ = new QCheckBox(QStringLiteral("星空背景"), this);
        starFieldCheck_->setToolTip(QStringLiteral("3D 地球模式下的深空星空与星系渲染"));
        starInteractiveCheck_ = new QCheckBox(QStringLiteral("星系交互"), this);
        starInteractiveCheck_->setToolTip(
            QStringLiteral("3D 模式下悬停/点击星系，触发 celestialHovered/celestialClicked"));
        grid->addWidget(starFieldCheck_, 0, 0);
        grid->addWidget(starInteractiveCheck_, 0, 1);
        s->layout->addLayout(grid);
        starFieldCheck_->setChecked(mapWidget_->starFieldEnabled());
        starInteractiveCheck_->setChecked(mapWidget_->starFieldInteractive());
        connect(starFieldCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setStarFieldEnabled(on);
            mapWidget_->update();
            setStatus(on ? QStringLiteral("3D-SPACE: 星空背景已启用")
                         : QStringLiteral("3D-SPACE: 星空背景已关闭"));
        });
        connect(starInteractiveCheck_, &QCheckBox::toggled, this, [this](bool on) {
            mapWidget_->setStarFieldInteractive(on);
            mapWidget_->update();
            setStatus(on ? QStringLiteral("3D-SPACE: 星系交互已启用（3D 模式下悬停/点击星系）")
                         : QStringLiteral("3D-SPACE: 星系交互已关闭"));
        });
    }
    addDemoButton(s, QStringLiteral("3D-SPACE"), QStringLiteral("进入 3D 星空与星系交互"),
                  QStringLiteral("切换到 3D 地球模式并开启星空/星系悬停与点击反馈"),
                  [this]() {
                      mapWidget_->setViewMode(ViewMode::Mode3D);
                      if (starFieldCheck_) {
                          starFieldCheck_->setChecked(true);
                      }
                      if (starInteractiveCheck_) {
                          starInteractiveCheck_->setChecked(true);
                      }
                      mapWidget_->setPitchDeg(25.0);
                      setStatus(QStringLiteral(
                          "3D-SPACE: 已进入 3D 地球星空模式；悬停/点击星系将显示名称与信息"));
                  });
}
