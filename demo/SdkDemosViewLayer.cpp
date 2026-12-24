#include "MainWindow.h"

#include "maplite/core/Extent.h"
#include "maplite/core/Map.h"
#include "maplite/core/Projection.h"
#include "maplite/core/TileGrid.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/layer/GpuPointLayer.h"
#include "maplite/layer/HeatmapLayer.h"
#include "maplite/layer/WindFieldLayer.h"
#include "maplite/qt/LayerListModel.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/CanvasTileSource.h"
#include "maplite/source/ProceduralTileGenerator.h"
#include "maplite/source/TileSource.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/VectorTileSource.h"
#include "maplite/source/XYZTileSource.h"

#include <QBuffer>
#include <QColor>
#include <QComboBox>
#include <QImage>
#include <QPainter>
#include <QRandomGenerator>
#include <QSignalBlocker>
#include <QTimer>
#include <memory>

void MainWindow::addViewDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("视图与投影"));

    addDemoButton(s, QStringLiteral("VIEW-01"), QStringLiteral("视图动画（分段漫游）"),
                  QStringLiteral("View::animateSequence 依次执行多段动画（北京 → 上海）"),
                  [this]() {
                      View* view = mapWidget_->map()->view();
                      view->setMode(ViewMode::Mode2D);
                      View::AnimationOptions a;
                      a.center = proj::fromLonLat(116.3974, 39.9093);
                      a.zoom = 10.0;
                      a.durationMs = 900;
                      View::AnimationOptions b;
                      b.center = proj::fromLonLat(121.4737, 31.2304);
                      b.zoom = 11.0;
                      b.rotationRad = 0.25;
                      b.durationMs = 1100;
                      view->animateSequence({a, b});
                      setStatus(QStringLiteral("VIEW-01: 分段视图动画进行中（北京 → 上海）"));
                  },
                  QStringLiteral("点击后自动播放「北京 → 上海」两段视图动画；"
                                 "可随时点击「退出演示」停止动画并停留在当前位置。"),
                  [this]() { mapWidget_->stopAnimations(); });

    addDemoButton(s, QStringLiteral("VIEW-01"), QStringLiteral("平滑飞行动画（flyToAnimated）"),
                  QStringLiteral("MapWidget 相机平滑飞行与倾角过渡动画"),
                  [this]() {
                      const bool nearBeijing =
                          std::abs(mapWidget_->centerLon() - 116.3974) < 1.0
                          && std::abs(mapWidget_->centerLat() - 39.9093) < 1.0;
                      if (nearBeijing) {
                          mapWidget_->flyToAnimated(121.4737, 31.2304, 11.0, 50.0, 1800);
                          setStatus(QStringLiteral("VIEW-01: 正在平滑飞往上海（1800ms）"));
                      } else {
                          mapWidget_->flyToAnimated(116.3974, 39.9093, 11.0, 50.0, 1800);
                          setStatus(QStringLiteral("VIEW-01: 正在平滑飞往北京（1800ms）"));
                      }
                  },
                  QStringLiteral("点击后若当前在北京附近则平滑飞往上海，否则飞回北京；"
                                 "飞行过程可随时点击「退出演示」立即停止。"),
                  [this]() { mapWidget_->stopAnimations(); });

    addDemoButton(s, QStringLiteral("VIEW-02"), QStringLiteral("视图内边距切换"),
                  QStringLiteral("View::setPadding 为左侧功能面板/控件预留空间，影响范围适配与像素映射"),
                  [this]() {
                      View* view = mapWidget_->map()->view();
                      if (view->hasPadding()) {
                          view->clearPadding();
                          setStatus(QStringLiteral("VIEW-02: 已清除视图内边距"));
                      } else {
                          view->setPadding(24.0, 180.0, 48.0, 24.0);
                          setStatus(QStringLiteral(
                              "VIEW-02: 已设置内边距 top24/right180/bottom48/left24"));
                      }
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在「无内边距」与「上24/右180/下48/左24 内边距」之间切换，"
                                 "观察范围适配与像素映射偏移；退出演示恢复无内边距。"),
                  [this]() {
                      mapWidget_->map()->view()->clearPadding();
                      mapWidget_->update();
                  });

    addDemoButton(s, QStringLiteral("VIEW-02"), QStringLiteral("范围适配与视图约束"),
                  QStringLiteral("fitExtent 适配范围 + setConstrainExtent / setConstrainResolution 约束视图"),
                  [this]() {
                      View* view = mapWidget_->map()->view();
                      if (view->hasConstrainExtent()) {
                          view->clearConstrainExtent();
                          view->setConstrainResolution(false);
                          setStatus(QStringLiteral("VIEW-02: 已清除范围约束与分辨率约束"));
                      } else {
                          const double lon = mapWidget_->centerLon();
                          const double lat = mapWidget_->centerLat();
                          const Extent wgs(lon - 0.35, lat - 0.25, lon + 0.35, lat + 0.25);
                          const Extent mapExt = proj::transformExtent(
                              wgs, QStringLiteral("EPSG:4326"), view->projectionCode());
                          view->setConstrainExtent(mapExt);
                          view->setConstrainResolution(true);
                          mapWidget_->fitExtent(lon - 0.3, lat - 0.2, lon + 0.3, lat + 0.2);
                          setStatus(QStringLiteral(
                              "VIEW-02: 已适配当前范围并启用范围约束 + 分辨率约束"));
                      }
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在「当前范围约束 + 分辨率约束」与「无约束」之间切换，"
                                 "可尝试拖动/缩放地图验证边界约束；退出演示清除全部约束。"),
                  [this]() {
                      View* view = mapWidget_->map()->view();
                      view->clearConstrainExtent();
                      view->setConstrainResolution(false);
                      mapWidget_->update();
                  });

    addDemoButton(s, QStringLiteral("VIEW-03"), QStringLiteral("世界投影切换（Equal Earth / Mollweide）"),
                  QStringLiteral("在 EPSG:3857、Equal Earth、Mollweide 之间切换世界投影"),
                  [this]() {
                      View* view = mapWidget_->map()->view();
                      static const QStringList codes = {
                          QStringLiteral("EPSG:3857"), proj::equalEarthEpsgCode(),
                          proj::mollweideCode()};
                      static int idx = 0;
                      idx = (idx + 1) % codes.size();
                      view->setProjection(codes.at(idx));
                      setStatus(QStringLiteral(
                          "VIEW-03: 已切换投影 %1（再次点击继续循环，退出恢复 EPSG:3857）")
                                    .arg(codes.at(idx)));
                      mapWidget_->update();
                  },
                  QStringLiteral("每次点击按 EPSG:3857 → Equal Earth → Mollweide 循环切换世界投影；"
                                 "退出演示恢复 EPSG:3857 并同步左侧投影下拉框。"),
                  [this]() {
                      mapWidget_->map()->view()->setProjection(QStringLiteral("EPSG:3857"));
                      if (projectionCombo_) {
                          const QSignalBlocker blocker(projectionCombo_);
                          projectionCombo_->setCurrentIndex(0);
                      }
                      mapWidget_->update();
                  });

    addDemoButton(s, QStringLiteral("VIEW-04"), QStringLiteral("自定义 512px 瓦片网格"),
                  QStringLiteral("CanvasTileSource + TileGrid::createXYZ(..., 512) 自定义瓦片网格渲染"),
                  [this]() {
                      using namespace maplite;
                      mapWidget_->map()->removeLayer(QStringLiteral("example-grid512"));
                      auto* src = new source::CanvasTileSource(mapWidget_);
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
                      auto lyr = std::make_shared<layer::TileLayer>();
                      lyr->setId(QStringLiteral("example-grid512"));
                      lyr->setName(QStringLiteral("512px 自定义网格"));
                      lyr->setTileSource(src);
                      lyr->setOpacity(0.85);
                      lyr->setZIndex(4);
                      mapWidget_->map()->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "VIEW-04: 已添加 512px 自定义瓦片网格图层（缩放查看瓦片编号）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加 512px 自定义瓦片网格图层，放大/缩小地图观察 512 像素网格与 "
                                 "z/x/y 编号；退出演示移除该示例图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-grid512")); });

    addDemoButton(s, QStringLiteral("VIEW-04"), QStringLiteral("HiDPI 实际像素比与显示倍率"),
                  QStringLiteral("显示倍率、实际像素比、清晰文字与帧率 HUD 状态查询"),
                  [this]() {
                      const QString scale =
                          mapWidget_->displayScalePercent() <= 0
                          ? QStringLiteral("自动")
                          : QStringLiteral("%1%").arg(mapWidget_->displayScalePercent());
                      setStatus(QStringLiteral(
                          "VIEW-04: 显示倍率 %1 · 实际像素比 %2 · 清晰文字 %3 · 帧率 %4 FPS / %5 ms")
                                    .arg(scale)
                                    .arg(mapWidget_->effectivePixelRatio(), 0, 'f', 2)
                                    .arg(mapWidget_->screenSpaceLabelsEnabled()
                                             ? QStringLiteral("开")
                                             : QStringLiteral("关"))
                                    .arg(mapWidget_->currentFps(), 0, 'f', 1)
                                    .arg(mapWidget_->currentFrameTimeMs(), 0, 'f', 2));
                  },
                  QStringLiteral("点击后在状态栏查看当前显示倍率、实际像素比、清晰文字开关与帧率/帧耗时；"
                                 "可在「快速控制」中切换显示倍率或勾选帧率 HUD 对比。无需退出。"));

    auto view05Connections = std::make_shared<QVector<QMetaObject::Connection>>();
    addDemoButton(s, QStringLiteral("VIEW-05"), QStringLiteral("视图事件与显式渲染刷新"),
                  QStringLiteral("监听 moveStarted / moveEnded / renderComplete，并调用 requestRender"),
                  [this, view05Connections]() {
                      View* view = mapWidget_->map()->view();
                      if (!mapWidget_->property("view05Connected").toBool()) {
                          view05Connections->append(
                              connect(view, &View::moveStarted, this, [this]() {
                                  mapWidget_->setProperty(
                                      "view05MoveCount",
                                      mapWidget_->property("view05MoveCount").toInt() + 1);
                              }));
                          view05Connections->append(
                              connect(view, &View::moveEnded, this, [this]() {
                                  mapWidget_->setProperty(
                                      "view05EndCount",
                                      mapWidget_->property("view05EndCount").toInt() + 1);
                              }));
                          view05Connections->append(
                              connect(mapWidget_, &qt::MapWidget::renderComplete, this, [this]() {
                                  mapWidget_->setProperty(
                                      "view05RenderCount",
                                      mapWidget_->property("view05RenderCount").toInt() + 1);
                              }));
                          mapWidget_->setProperty("view05Connected", true);
                      }
                      mapWidget_->requestRender();
                      setStatus(QStringLiteral(
                          "VIEW-05: moveStarted %1 / moveEnded %2 / renderComplete %3；"
                          "拖动或缩放地图观察计数变化，退出取消监听")
                                    .arg(mapWidget_->property("view05MoveCount").toInt())
                                    .arg(mapWidget_->property("view05EndCount").toInt())
                                    .arg(mapWidget_->property("view05RenderCount").toInt()));
                  },
                  QStringLiteral("点击后注册 moveStarted / moveEnded / renderComplete 监听并调用 "
                                 "requestRender()；拖动或缩放地图，再点击按钮查看状态栏计数变化。"),
                  [this, view05Connections]() {
                      for (const QMetaObject::Connection& c : *view05Connections) {
                          QObject::disconnect(c);
                      }
                      view05Connections->clear();
                      mapWidget_->setProperty("view05Connected", false);
                      mapWidget_->setProperty("view05MoveCount", 0);
                      mapWidget_->setProperty("view05EndCount", 0);
                      mapWidget_->setProperty("view05RenderCount", 0);
                  });
}

void MainWindow::addLayerDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("图层与渲染"));

    // REQ-LAYER-01 多瓦片图层叠加
    addDemoButton(s, QStringLiteral("LAYER-01"), QStringLiteral("多瓦片图层叠加（半透明）"),
                  QStringLiteral("自定义 tileLoadFunction 生成半透明叠加瓦片图层"),
                  [this]() {
                      auto map = mapWidget_->map();
                      map->removeLayer(QStringLiteral("example-overlay"));
                      auto* src = new source::XYZTileSource(mapWidget_);
                      src->setUrlTemplate(QStringLiteral("custom://overlay/{z}/{x}/{y}.png"));
                      src->setTileLoadFunction([](const TileCoord& coord, const QString&,
                                                  source::TileLoadCallback cb) {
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
                      auto lyr = std::make_shared<layer::TileLayer>();
                      lyr->setId(QStringLiteral("example-overlay"));
                      lyr->setName(QStringLiteral("示例叠加瓦片层"));
                      lyr->setTileSource(src);
                      lyr->setOpacity(0.55);
                      lyr->setZIndex(1);
                      map->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-01: 已添加半透明叠加瓦片图层（透明度 0.55）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加半透明橙色自定义叠加瓦片层（z/x/y 编号）；可在右侧图层面板调整透明度，"
                                 "退出演示移除该叠加层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-overlay")); });

    // REQ-LAYER-06 矢量瓦片图层
    addDemoButton(s, QStringLiteral("LAYER-06"), QStringLiteral("矢量瓦片图层示例"),
                  QStringLiteral("VectorTileSource 自定义加载 MVT、样式渲染与点击属性查询"),
                  [this]() {
                      auto map = mapWidget_->map();
                      map->removeLayer(QStringLiteral("example-vt"));
                      auto* src = new source::VectorTileSource(mapWidget_);
                      src->setDiskCacheEnabled(false);
                      src->setUrlTemplate(QStringLiteral("custom://vt/{z}/{x}/{y}.pbf"));
                      src->setTileLoadFunction([](const TileCoord&,
                                                  const QString&,
                                                  source::TileLoadCallback cb) {
                          format::MvtLayer ml;
                          ml.name = QStringLiteral("demo");
                          ml.extent = 4096;
                          auto pt = std::make_shared<Feature>(
                              QStringLiteral("center"),
                              std::make_shared<geom::Point>(Coordinate(2048, 2048)));
                          pt->properties().insert(QStringLiteral("name"),
                                                  QStringLiteral("示例矢量瓦片点"));
                          QVector<Coordinate> ring = {
                              Coordinate(600, 600), Coordinate(3400, 600),
                              Coordinate(3400, 3400), Coordinate(600, 3400),
                              Coordinate(600, 600)};
                          auto poly = std::make_shared<Feature>(
                              QStringLiteral("area"),
                              std::make_shared<geom::Polygon>(
                                  QVector<QVector<Coordinate>>{ring}));
                          poly->properties().insert(QStringLiteral("name"),
                                                    QStringLiteral("示例矢量瓦片面"));
                          ml.features = {poly, pt};
                          format::MvtTile tile;
                          tile.layers = {ml};
                          format::MvtFormat fmt;
                          cb(fmt.writeTile(tile, false), QString());
                      });
                      auto lyr = std::make_shared<layer::VectorTileLayer>();
                      lyr->setId(QStringLiteral("example-vt"));
                      lyr->setName(QStringLiteral("示例矢量瓦片图层"));
                      lyr->setSource(src);
                      lyr->setZIndex(12);
                      style::Style st;
                      st.fill->color = QColor(30, 136, 229, 70);
                      st.stroke->color = QColor(21, 101, 192, 235);
                      st.stroke->width = 2.0f;
                      style::CircleStyle dot;
                      dot.radius = 7.0f;
                      dot.fill.color = QColor(255, 87, 34, 255);
                      dot.stroke.color = QColor(255, 255, 255, 255);
                      dot.stroke.width = 1.5f;
                      st.circle = dot;
                      lyr->setStyle(st);
                      map->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-06: 矢量瓦片图层已添加（MVT 加载/样式渲染/可点击查询）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加示例 MVT 矢量瓦片图层，地图上显示蓝色面和橙色点；"
                                 "可单击要素查询属性，退出演示移除该图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-vt")); });

    // REQ-LAYER-02 裁剪/卷帘/放大镜
    addDemoButton(s, QStringLiteral("LAYER-02"), QStringLiteral("图层卷帘对比与放大镜"),
                  QStringLiteral("setLayerSwipe 视口卷帘 + setMagnifierEnabled 指针放大镜"),
                  [this]() {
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
                          },
                          1.0, 6);
                      mapWidget_->setLayerSwipe(id, 0.5, Qt::Vertical);
                      mapWidget_->setMagnifierOptions(90.0, 2.5);
                      mapWidget_->setMagnifierCenter(
                          QPointF(mapWidget_->width() * 0.5, mapWidget_->height() * 0.5));
                      mapWidget_->setMagnifierEnabled(true);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-02: 已添加卷帘对比层（左半显示）与指针放大镜"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加卷帘对比层（仅左侧显示）并开启中央放大镜；拖动地图或缩放观察卷帘与放大效果。"),
                  [this]() {
                      mapWidget_->setMagnifierEnabled(false);
                      if (mapWidget_->map()->layerById(QStringLiteral("example-swipe"))) {
                          mapWidget_->clearLayerClipping(QStringLiteral("example-swipe"));
                      }
                      removeExampleLayer(QStringLiteral("example-swipe"));
                  });

    addDemoButton(s, QStringLiteral("LAYER-02"), QStringLiteral("图层裁剪与范围限制"),
                  QStringLiteral("setLayerClipGeometry 多边形裁剪 + setLayerExtentLimit 范围限制，可点击切换"),
                  [this]() {
                      using namespace maplite;
                      const QString id = QStringLiteral("example-clip");
                      if (!mapWidget_->map()->layerById(id)) {
                          mapWidget_->addCanvasTileLayer(
                              id,
                              [](const TileCoord& c, int size) {
                                  QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
                                  img.fill(((c.x + c.y) & 1) ? QColor(0, 172, 193, 120)
                                                            : QColor(142, 36, 170, 120));
                                  QPainter p(&img);
                                  p.setPen(QPen(QColor(255, 255, 255, 200), 2.0));
                                  p.drawRect(3, 3, size - 7, size - 7);
                                  p.setPen(Qt::white);
                                  p.drawText(QRect(0, 0, size, size), Qt::AlignCenter,
                                             QStringLiteral("裁剪示例 %1/%2/%3")
                                                 .arg(c.z).arg(c.x).arg(c.y));
                                  p.end();
                                  return img;
                              },
                              0.9, 6);
                          clipDemoActive_ = false;
                      }
                      if (!clipDemoActive_) {
                          const Coordinate center = mapWidget_->map()->view()->center();
                          const double r = mapWidget_->map()->view()->resolution() * 170.0;
                          auto clip = std::make_shared<geom::Polygon>(
                              QVector<QVector<Coordinate>>{
                                  {Coordinate(center.x - r, center.y - r),
                                   Coordinate(center.x + r, center.y - r),
                                   Coordinate(center.x + r, center.y + r),
                                   Coordinate(center.x - r, center.y + r),
                                   Coordinate(center.x - r, center.y - r)}});
                          mapWidget_->setLayerClipGeometry(id, clip);
                          mapWidget_->setLayerExtentLimit(
                              id, Extent(center.x - r * 1.25, center.y - r * 1.25,
                                         center.x + r * 1.25, center.y + r * 1.25));
                          clipDemoActive_ = true;
                          setStatus(QStringLiteral(
                              "LAYER-02: 已对示例瓦片层应用多边形裁剪与范围限制（仅中央区域显示）"));
                      } else {
                          mapWidget_->clearLayerClipping(id);
                          clipDemoActive_ = false;
                          setStatus(QStringLiteral("LAYER-02: 已清除图层裁剪与范围限制"));
                      }
                      refreshLayerPanel();
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加棋盘格示例瓦片层并应用中央多边形裁剪与范围限制；再次点击可切换清除裁剪，"
                                 "退出演示会清除裁剪并移除示例层。"),
                  [this]() {
                      const QString id = QStringLiteral("example-clip");
                      if (mapWidget_->map()->layerById(id)) {
                          mapWidget_->clearLayerClipping(id);
                      }
                      clipDemoActive_ = false;
                      removeExampleLayer(id);
                  });

    // REQ-LAYER-03 Canvas / 自定义图层 / 网格调试
    addDemoButton(s, QStringLiteral("LAYER-03"), QStringLiteral("Canvas 瓦片/自定义图层/网格调试"),
                  QStringLiteral("addCanvasTileLayer + setTileGridDebugEnabled + setCustomLayerRenderer"),
                  [this]() {
                      using namespace maplite;
                      mapWidget_->addCanvasTileLayer(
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
                          },
                          0.9, 7);
                      mapWidget_->setTileGridDebugEnabled(true);
                      mapWidget_->setCustomLayerRenderer(
                          QStringLiteral("example-overlay"),
                          [](QPainter& p, const QSize& size, const render::MapCamera&) {
                              p.save();
                              p.setPen(QColor(255, 255, 255, 230));
                              p.setBrush(QColor(20, 30, 46, 170));
                              p.drawRoundedRect(QRectF(10, 10, 240, 30), 6, 6);
                              p.drawText(QRectF(10, 10, 240, 30), Qt::AlignCenter,
                                         QStringLiteral("自定义图层渲染回调 / 网格调试"));
                              p.restore();
                              Q_UNUSED(size);
                          });
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-03: 已添加 Canvas 瓦片图层、网格调试与自定义图层回调"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加 Canvas 程序化瓦片图层、开启瓦片网格与 z/x/y 调试标记，并显示左上角自定义图层回调；"
                                 "退出演示会移除图层、关闭网格与自定义回调。"),
                  [this]() {
                      mapWidget_->setTileGridDebugEnabled(false);
                      mapWidget_->removeCustomLayerRenderer(QStringLiteral("example-overlay"));
                      removeExampleLayer(QStringLiteral("example-canvas"));
                      mapWidget_->update();
                  });

    // REQ-LAYER-04 热力图
    addDemoButton(s, QStringLiteral("LAYER-04"), QStringLiteral("热力图图层"),
                  QStringLiteral("HeatmapLayer 带权重随机点密度渲染，缩放时半径保持屏幕像素不变"),
                  [this]() {
                      using namespace maplite;
                      mapWidget_->map()->removeLayer(QStringLiteral("example-heatmap"));
                      auto* src = new source::VectorSource(mapWidget_);
                      const double lon0 = mapWidget_->centerLon();
                      const double lat0 = mapWidget_->centerLat();
                      QRandomGenerator rng(20261223u);
                      for (int i = 0; i < 80; ++i) {
                          const double lon = lon0 + (rng.generateDouble() - 0.5) * 0.12;
                          const double lat = lat0 + (rng.generateDouble() - 0.5) * 0.09;
                          auto f = std::make_shared<Feature>(
                              QStringLiteral("heat-%1").arg(i),
                              std::make_shared<geom::Point>(proj::fromLonLat(lon, lat)));
                          f->properties().insert(QStringLiteral("weight"),
                                                 0.5 + rng.generateDouble() * 2.5);
                          src->addFeature(f);
                      }
                      auto lyr = std::make_shared<layer::HeatmapLayer>();
                      lyr->setId(QStringLiteral("example-heatmap"));
                      lyr->setName(QStringLiteral("示例热力图"));
                      lyr->setSource(src);
                      lyr->setRadiusPx(28);
                      lyr->setBlur(0.55);
                      lyr->setWeightProperty(QStringLiteral("weight"));
                      lyr->setZIndex(16);
                      lyr->setOpacity(0.9);
                      lyr->setGradient(
                          {{0.0, QColor(0, 0, 255, 0)}, {0.25, QColor(0, 128, 255, 150)},
                           {0.5, QColor(0, 220, 120, 190)}, {0.75, QColor(255, 220, 0, 210)},
                           {1.0, QColor(255, 40, 0, 235)}});
                      mapWidget_->map()->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-04: 已添加带权重热力图（80 个随机点，缩放查看半径不变）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在当前位置添加 80 个带权重的随机热力点；缩放地图观察热力半径保持屏幕像素不变，"
                                 "退出演示移除热力图。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-heatmap")); });

    // REQ-LAYER-05 GPU 批量点
    addDemoButton(s, QStringLiteral("LAYER-05"), QStringLiteral("GPU 批量点图层"),
                  QStringLiteral("GpuPointLayer 使用 OpenGL 3.3 着色器批量绘制点精灵"),
                  [this]() {
                      using namespace maplite;
                      mapWidget_->map()->removeLayer(QStringLiteral("example-gpu-points"));
                      auto lyr = std::make_shared<layer::GpuPointLayer>();
                      lyr->setId(QStringLiteral("example-gpu-points"));
                      lyr->setName(QStringLiteral("GPU 批量点"));
                      lyr->setZIndex(17);
                      lyr->setOpacity(0.95);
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
                      lyr->setPoints(pts);
                      mapWidget_->map()->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-05: 已添加 400 个 GPU 批量点（GL 着色器渲染，离屏导出为 CPU 回退）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在视图中心添加 400 个彩色螺旋排列的 GPU 批量点精灵；缩放/平移观察渲染，"
                                 "退出演示移除该图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-gpu-points")); });

    // REQ-LAYER-07 风场
    addDemoButton(s, QStringLiteral("LAYER-07"), QStringLiteral("风场流线与箭头"),
                  QStringLiteral("WindFieldLayer 气旋型风场，流线与箭头按速度着色并动态推进相位"),
                  [this]() {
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
                              u[y * N + x] = static_cast<float>(-ny * 12.0 + 4.0);
                              v[y * N + x] = static_cast<float>(nx * 12.0);
                          }
                      }
                      auto lyr = std::make_shared<layer::WindFieldLayer>();
                      lyr->setId(QStringLiteral("example-wind"));
                      lyr->setName(QStringLiteral("示例风场"));
                      lyr->setZIndex(18);
                      lyr->setField(N, N, u, v, Extent(c.x - r, c.y - r, c.x + r, c.y + r));
                      lyr->setDensity(12);
                      lyr->setLineLengthPx(46.0);
                      lyr->setArrowSizePx(8.0);
                      lyr->setSpeedRange(0.0, 14.0);
                      lyr->setColorStops(
                          {{0.0, QColor(33, 150, 243)}, {0.5, QColor(0, 200, 83)},
                           {0.8, QColor(255, 235, 59)}, {1.0, QColor(244, 67, 54)}});
                      lyr->setAnimationPhase(0.0);
                      mapWidget_->map()->addLayer(lyr);
                      if (windAnimTimer_) {
                          windAnimTimer_->start();
                      }
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-07: 已添加气旋风场图层（流线 + 箭头，按速度着色，动画运行中）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在当前位置添加 16×16 气旋风场并自动播放流线动画；观察按速度着色的流线与箭头，"
                                 "退出演示停止动画并移除风场图层。"),
                  [this]() {
                      if (windAnimTimer_) {
                          windAnimTimer_->stop();
                      }
                      removeExampleLayer(QStringLiteral("example-wind"));
                  });

    // 图层组（LayerGroup）
    addDemoButton(s, QStringLiteral("LAYER-GROUP"), QStringLiteral("图层组（LayerGroup）"),
                  QStringLiteral("LayerGroup 组合多个子图层，组显隐与透明度递归作用于子图层"),
                  [this]() {
                      using namespace maplite;
                      auto map = mapWidget_->map();
                      map->removeLayer(QStringLiteral("example-group"));
                      auto group = std::make_shared<layer::LayerGroup>();
                      group->setId(QStringLiteral("example-group"));
                      group->setName(QStringLiteral("示例图层组"));
                      group->setOpacity(0.85);
                      group->setZIndex(8);

                      auto* srcA = new source::CanvasTileSource(mapWidget_);
                      srcA->setRenderFunction([](const TileCoord& c, int size) {
                          QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
                          img.fill(QColor(255, 193, 7, 130));
                          QPainter p(&img);
                          p.setPen(QPen(QColor(255, 255, 255, 200), 3.0));
                          p.drawRect(6, 6, size - 12, size - 12);
                          p.setPen(QColor(60, 40, 0));
                          p.drawText(QRect(0, 0, size, size), Qt::AlignCenter,
                                     QStringLiteral("组内子层A\n%1/%2/%3").arg(c.z).arg(c.x).arg(c.y));
                          p.end();
                          return img;
                      });
                      auto childA = std::make_shared<layer::TileLayer>();
                      childA->setId(QStringLiteral("example-group-a"));
                      childA->setName(QStringLiteral("组内瓦片层 A"));
                      childA->setTileSource(srcA);
                      childA->setOpacity(0.7);
                      childA->setZIndex(8);
                      group->addLayer(childA);

                      auto* srcB = new source::CanvasTileSource(mapWidget_);
                      srcB->setRenderFunction([](const TileCoord&, int size) {
                          QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
                          img.fill(Qt::transparent);
                          QPainter p(&img);
                          p.setPen(QPen(QColor(33, 150, 243, 220), 4.0));
                          p.setBrush(QColor(33, 150, 243, 60));
                          p.drawEllipse(QRectF(size * 0.25, size * 0.25, size * 0.5, size * 0.5));
                          p.end();
                          return img;
                      });
                      auto childB = std::make_shared<layer::TileLayer>();
                      childB->setId(QStringLiteral("example-group-b"));
                      childB->setName(QStringLiteral("组内瓦片层 B"));
                      childB->setTileSource(srcB);
                      childB->setOpacity(0.75);
                      childB->setZIndex(9);
                      group->addLayer(childB);

                      map->addLayer(group);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "LAYER-GROUP: 已添加图层组（含 2 个子图层），在右侧勾选可整组显隐"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加包含 2 个子图层的 LayerGroup；在右侧图层面板勾选/取消或调整透明度可整组生效，"
                                 "退出演示移除整个图层组。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-group")); });
}
