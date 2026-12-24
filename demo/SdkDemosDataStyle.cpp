#include "MainWindow.h"

#include "maplite/core/Extent.h"
#include "maplite/core/Map.h"
#include "maplite/core/Overlay.h"
#include "maplite/core/Projection.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/format/VectorFormats.h"
#include "maplite/format/WktFormat.h"
#include "maplite/geom/Geometry.h"
#include "maplite/geom/GeometryOps.h"
#include "maplite/interaction/FeatureAnimation.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/render/VectorStyleRenderer.h"
#include "maplite/source/ClusterSource.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/VectorTileSource.h"
#include "maplite/style/LabelDeclutter.h"
#include "maplite/style/RichText.h"
#include "maplite/style/StyleExpression.h"

#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <cmath>
#include <memory>

namespace {

maplite::style::Style demoTextStyle(const QString& text, double offsetY, float fontSize = 12.0f)
{
    maplite::style::Style s;
    s.fill.reset();
    s.stroke.reset();
    maplite::style::TextStyle t;
    t.text = text;
    t.fontSize = fontSize;
    t.bold = true;
    t.fill = maplite::style::Fill{QColor(22, 42, 72)};
    maplite::style::Stroke halo;
    halo.color = QColor(255, 255, 255, 235);
    halo.width = 3.0f;
    t.stroke = halo;
    t.textAlign = maplite::style::TextAlign::Center;
    t.textBaseline = maplite::style::TextBaseline::Middle;
    t.offsetY = offsetY;
    s.text = t;
    return s;
}

} // namespace

void MainWindow::addDataDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("数据与格式"));

    // REQ-DATA-01 矢量格式解析
    addDemoButton(s, QStringLiteral("DATA-01"),
                  QStringLiteral("矢量格式解析（KML/GPX/IGC/OSM/TopoJSON/WKB/WKT）"),
                  QStringLiteral("各格式解析为 Feature 并统一投影变换后加入矢量数据源"),
                  [this]() {
                      using namespace maplite;
                      format::VectorReadOptions opt;
                      opt.featureProjection = mapWidget_->map()->view()->projectionCode();
                      QVector<std::shared_ptr<Feature>> all;
                      const QString kml = QStringLiteral(
                          "<kml><Placemark><name>KML点</name><Point><coordinates>116.38,39.92"
                          "</coordinates></Point></Placemark></kml>");
                      all += format::KmlFormat().readFeatures(kml.toUtf8(), opt);
                      const QString gpx = QStringLiteral(
                          "<gpx><wpt lat=\"39.93\" lon=\"116.40\"><name>GPX点</name></wpt>"
                          "<trk><name>GPX轨迹</name><trkseg>"
                          "<trkpt lat=\"39.90\" lon=\"116.40\"/>"
                          "<trkpt lat=\"39.95\" lon=\"116.42\"/></trkseg></trk></gpx>");
                      all += format::GpxFormat().readFeatures(gpx.toUtf8(), opt);
                      const QString igc = QStringLiteral(
                          "HFPLTPILOT:Demo\r\nB1200004000000N11600000EA0100001000\r\n"
                          "B1201004010000N11601000EA0110001100\r\n");
                      all += format::IgcFormat().readFeatures(igc.toUtf8(), opt);
                      const QString osm = QStringLiteral(
                          "<osm version=\"0.6\"><node id=\"1\" lat=\"39.90\" lon=\"116.39\"/>"
                          "<node id=\"2\" lat=\"39.90\" lon=\"116.41\"/>"
                          "<node id=\"3\" lat=\"39.92\" lon=\"116.41\"/>"
                          "<node id=\"4\" lat=\"39.92\" lon=\"116.39\"/>"
                          "<node id=\"5\" lat=\"39.90\" lon=\"116.39\"/>"
                          "<way id=\"10\"><nd ref=\"1\"/><nd ref=\"2\"/><nd ref=\"3\"/>"
                          "<nd ref=\"4\"/><nd ref=\"5\"/><tag k=\"name\" v=\"OSM示例面\"/>"
                          "</way></osm>");
                      all += format::OsmXmlFormat().readFeatures(osm.toUtf8(), opt);
                      const QString topo = QStringLiteral(
                          "{\"type\":\"Topology\",\"transform\":{\"scale\":[1,1],"
                          "\"translate\":[0,0]},\"arcs\":[[[0,0],[10,10],[-5,5]]],"
                          "\"objects\":{\"l\":{\"type\":\"LineString\",\"arcs\":[0],"
                          "\"properties\":{\"name\":\"Topo线\"}}}}");
                      all += format::TopoJsonFormat().readFeatures(topo.toUtf8(), opt);
                      format::WkbFormat wkb;
                      auto wkbFeats = wkb.readFeatures(
                          wkb.writeGeometry(geom::Point(Coordinate(116.44, 39.92))), opt);
                      for (const auto& f : wkbFeats) {
                          if (f) {
                              f->properties().insert(QStringLiteral("name"),
                                                    QStringLiteral("WKB点"));
                          }
                      }
                      all += wkbFeats;
                      format::WktFormat wkt;
                      format::WktReadOptions wopt;
                      wopt.dataProjection = QStringLiteral("EPSG:4326");
                      wopt.featureProjection = opt.featureProjection;
                      if (auto g = wkt.readGeometry(
                              QStringLiteral("LINESTRING (116.38 39.90, 116.42 39.93)"), wopt)) {
                          auto wf = std::make_shared<Feature>(QStringLiteral("wkt-line"), g);
                          wf->properties().insert(QStringLiteral("name"),
                                                  QStringLiteral("WKT线"));
                          all.append(wf);
                      }
                      removeDemoFeatures(QStringLiteral("DATA-01"));
                      for (const auto& f : all) {
                          if (f) {
                              f->properties().insert(QStringLiteral("example"),
                                                     QStringLiteral("DATA-01"));
                          }
                      }
                      mapWidget_->demoVectorSource()->addFeatures(all);
                      setStatus(QStringLiteral(
                          "DATA-01: 已解析 KML/GPX/IGC/OSM/TopoJSON/WKB/WKT 示例要素 %1 条")
                                    .arg(all.size()));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击解析内置 KML/GPX/IGC/OSM/TopoJSON/WKB/WKT 示例数据并加入矢量图层，"
                                 "在地图上查看解析结果；退出演示移除本次新增的示例要素。"),
                  [this]() { removeDemoFeatures(QStringLiteral("DATA-01")); });

    // REQ-DATA-02 几何运算
    addDemoButton(s, QStringLiteral("DATA-02"), QStringLiteral("几何运算（缓冲/平滑/经纬网格）"),
                  QStringLiteral("buffer 点缓冲 + chaikinSmooth 平滑 + interpolate 取点 + graticule 经纬网格"),
                  [this]() {
                      using namespace maplite;
                      const QString projCode = mapWidget_->map()->view()->projectionCode();
                      const double lon = mapWidget_->centerLon();
                      const double lat = mapWidget_->centerLat();
                      const double res = mapWidget_->map()->view()->resolution();
                      const Coordinate c = mapWidget_->map()->view()->center();
                      QVector<std::shared_ptr<Feature>> feats;
                      auto buf = geom::ops::buffer(geom::Point(c), res * 60.0, 36);
                      if (buf) {
                          auto f = std::make_shared<Feature>(QStringLiteral("example-buffer"), buf);
                          f->properties().insert(QStringLiteral("name"),
                                                 QStringLiteral("缓冲示例"));
                          feats.append(f);
                      }
                      const QVector<Coordinate> lineCoords = {
                          Coordinate(c.x - res * 160.0, c.y - res * 20.0),
                          Coordinate(c.x - res * 80.0, c.y + res * 50.0),
                          Coordinate(c.x, c.y - res * 40.0),
                          Coordinate(c.x + res * 80.0, c.y + res * 40.0),
                          Coordinate(c.x + res * 160.0, c.y - res * 10.0)};
                      const auto smooth = geom::ops::chaikinSmooth(lineCoords, 2, false);
                      auto smoothFeature = std::make_shared<Feature>(
                          QStringLiteral("example-smooth"),
                          std::make_shared<geom::LineString>(smooth));
                      smoothFeature->properties().insert(QStringLiteral("name"),
                                                         QStringLiteral("平滑线"));
                      feats.append(smoothFeature);
                      Coordinate mid;
                      if (geom::ops::interpolate(lineCoords, 0.5, &mid)) {
                          auto midFeature = std::make_shared<Feature>(
                              QStringLiteral("example-mid"),
                              std::make_shared<geom::Point>(mid));
                          midFeature->properties().insert(QStringLiteral("name"),
                                                          QStringLiteral("中点"));
                          feats.append(midFeature);
                      }
                      const auto grid = geom::ops::graticule(
                          lon - 0.2, lat - 0.15, lon + 0.2, lat + 0.15, 0.05, projCode);
                      for (const auto& f : grid) {
                          if (f) {
                              feats.append(f);
                          }
                      }
                      removeDemoFeatures(QStringLiteral("DATA-02"));
                      for (const auto& f : feats) {
                          if (f) {
                              f->properties().insert(QStringLiteral("example"),
                                                     QStringLiteral("DATA-02"));
                          }
                      }
                      mapWidget_->demoVectorSource()->addFeatures(feats);
                      setStatus(QStringLiteral(
                          "DATA-02: 已添加点缓冲、Chaikin 平滑线、插值中点与经纬网格要素 %1 条")
                                    .arg(feats.size()));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在当前视图中心计算点缓冲、Chaikin 平滑线、插值中点与 0.05° 经纬网格并叠加显示；"
                                 "退出演示移除本次新增的运算要素。"),
                  [this]() { removeDemoFeatures(QStringLiteral("DATA-02")); });

    // REQ-DATA-03 要素动画
    auto currentAnimator = std::make_shared<QPointer<FeatureAnimator>>();
    addDemoButton(s, QStringLiteral("DATA-03"), QStringLiteral("要素动画（沿路径移动/逐帧）"),
                  QStringLiteral("FeatureAnimator 沿闭合路径移动要素、逐帧更新属性并循环"),
                  [this, currentAnimator]() {
                      using namespace maplite;
                      if (*currentAnimator) {
                          (*currentAnimator)->stop();
                          (*currentAnimator)->deleteLater();
                          currentAnimator->clear();
                      }
                      removeDemoFeatures(QStringLiteral("DATA-03"));
                      const double lon = mapWidget_->centerLon();
                      const double lat = mapWidget_->centerLat();
                      const Coordinate c = proj::fromLonLat(lon, lat);
                      const double dx = mapWidget_->map()->view()->resolution() * 80.0;
                      auto f = std::make_shared<Feature>(QStringLiteral("example-anim"),
                                                         std::make_shared<geom::Point>(c));
                      f->properties().insert(QStringLiteral("name"),
                                             QStringLiteral("动画帧 0"));
                      f->properties().insert(QStringLiteral("example"),
                                             QStringLiteral("DATA-03"));
                      mapWidget_->demoVectorSource()->addFeature(f);
                      auto* anim = new FeatureAnimator(mapWidget_->demoVectorSource(),
                                                       QStringLiteral("example-anim"),
                                                       mapWidget_);
                      anim->setPath({c, Coordinate(c.x + dx, c.y),
                                     Coordinate(c.x + dx, c.y + dx),
                                     Coordinate(c.x, c.y + dx), c});
                      anim->setDurationMs(6000);
                      anim->setLoop(true);
                      anim->setFrameCount(8);
                      anim->setFrameProperty(QStringLiteral("frame"));
                      anim->setUpdateCallback([](Feature& feat, double, int frame) {
                          feat.properties().insert(QStringLiteral("name"),
                                                   QStringLiteral("动画帧 %1").arg(frame));
                      });
                      QTimer::singleShot(6500, anim, &QObject::deleteLater);
                      anim->start();
                      *currentAnimator = anim;
                      setStatus(QStringLiteral(
                          "DATA-03: 已启动要素沿路径移动与逐帧动画（6 秒后自动结束；可点击退出立即停止）"));
                  },
                  QStringLiteral("点击在当前位置添加动画要素并沿闭合方形路径循环移动、逐帧更新名称，约 6 秒后自动结束；"
                                 "再次点击会重启，点击「退出演示」立即停止动画并移除动画要素。"),
                  [this, currentAnimator]() {
                      if (*currentAnimator) {
                          (*currentAnimator)->stop();
                          (*currentAnimator)->deleteLater();
                          currentAnimator->clear();
                      }
                      removeDemoFeatures(QStringLiteral("DATA-03"));
                  });

    // REQ-DATA-04 点聚合
    auto clusterSource = std::make_shared<QPointer<source::ClusterSource>>();
    addDemoButton(s, QStringLiteral("DATA-04"), QStringLiteral("点聚合随视图缩放联动"),
                  QStringLiteral("ClusterSource::attachToView 按像素距离聚合，缩放自动重算"),
                  [this, clusterSource]() {
                      using namespace maplite;
                      mapWidget_->map()->removeLayer(QStringLiteral("example-cluster"));
                      if (*clusterSource) {
                          (*clusterSource)->deleteLater();
                          clusterSource->clear();
                      }
                      auto* cluster = new source::ClusterSource(mapWidget_);
                      cluster->setSource(mapWidget_->demoVectorSource());
                      cluster->setDistancePx(40.0);
                      cluster->attachToView(mapWidget_->map()->view());
                      *clusterSource = cluster;
                      auto lyr = std::make_shared<layer::VectorLayer>();
                      lyr->setId(QStringLiteral("example-cluster"));
                      lyr->setName(QStringLiteral("示例点聚合"));
                      lyr->setSource(cluster);
                      lyr->setZIndex(11);
                      lyr->setStyleFunction([](const Feature& f, double) {
                          style::Style st;
                          const int count = f.property(QStringLiteral("features"), 1).toInt();
                          const double radius =
                              count > 1 ? 9.0 + std::sqrt(static_cast<double>(count)) * 4.0
                                        : 5.0;
                          style::CircleStyle circle;
                          circle.radius = static_cast<float>(radius);
                          circle.fill.color = count > 1 ? QColor(229, 57, 53, 220)
                                                        : QColor(255, 152, 0, 230);
                          circle.stroke.color = QColor(255, 255, 255, 240);
                          circle.stroke.width = 2.0f;
                          st.circle = circle;
                          if (count > 1) {
                              style::TextStyle t;
                              t.text = QString::number(count);
                              t.fontSize = 12.0f;
                              t.bold = true;
                              t.color = Qt::white;
                              t.textAlign = style::TextAlign::Center;
                              st.text = t;
                          }
                          return st;
                      });
                      mapWidget_->map()->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "DATA-04: 已添加与 View 联动的点聚合图层（缩放自动重算）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加与视图联动的点聚合图层（红色聚合点带计数，橙色为单点）；"
                                 "缩放地图观察聚合结果自动重算，退出演示移除聚合图层。"),
                  [this, clusterSource]() {
                      removeExampleLayer(QStringLiteral("example-cluster"));
                      if (*clusterSource) {
                          (*clusterSource)->deleteLater();
                          clusterSource->clear();
                      }
                  });
}

void MainWindow::addStyleDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("样式与注记"));

    // REQ-STYLE-01 样式表达式与过滤
    addDemoButton(s, QStringLiteral("STYLE-01"),
                  QStringLiteral("样式表达式与属性过滤"),
                  QStringLiteral("StyleExpression::makeFilter + makeStyleFunction 声明式样式"),
                  [this]() {
                      using namespace maplite;
                      auto lyr = std::dynamic_pointer_cast<layer::VectorLayer>(
                          mapWidget_->map()->layerById(QStringLiteral("vectors")));
                      if (!lyr) {
                          return;
                      }
                      lyr->setCustomFeatureRenderer({});
                      const QJsonArray filter = QJsonDocument::fromJson(
                          QByteArrayLiteral(R"(["!=",["get","example"],"hidden"])")).array();
                      lyr->setFilter(style::StyleExpression::makeFilter(QJsonValue(filter)));
                      QJsonObject obj;
                      obj.insert(
                          QStringLiteral("circle"),
                          QJsonObject{{QStringLiteral("radius"),
                                       QJsonValue(QJsonArray{
                                           QStringLiteral("+"), 4.0,
                                           QJsonValue(QJsonArray{QStringLiteral("get"),
                                                                 QStringLiteral("weight")})})},
                                      {QStringLiteral("color"),
                                       QJsonValue(QJsonArray{QStringLiteral("get"),
                                                             QStringLiteral("color")})}});
                      lyr->setStyleFunction(style::StyleExpression::makeStyleFunction(obj));
                      setStatus(QStringLiteral(
                          "STYLE-01: 已应用表达式样式函数与过滤（示例要素可见）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击对矢量图层应用声明式表达式样式（按 weight 计算半径、按 color 着色）与属性过滤；"
                                 "退出演示恢复图层默认符号样式并清除过滤。"),
                  [this]() { resetVectorLayerStyle(); });

    // REQ-STYLE-02 渐变填充
    addDemoButton(s, QStringLiteral("STYLE-02"), QStringLiteral("渐变填充与图标滤镜示例"),
                  QStringLiteral("Fill 线性渐变填充 + CircleStyle 叠加"),
                  [this]() {
                      using namespace maplite;
                      auto lyr = std::dynamic_pointer_cast<layer::VectorLayer>(
                          mapWidget_->map()->layerById(QStringLiteral("vectors")));
                      if (!lyr) {
                          return;
                      }
                      lyr->setFilter({});
                      lyr->setCustomFeatureRenderer({});
                      style::Style st;
                      style::Fill grad;
                      grad.gradientStops = {{0.0, QColor(255, 99, 71, 150)},
                                            {1.0, QColor(30, 144, 255, 150)}};
                      grad.gradientType = style::Fill::GradientType::Linear;
                      grad.gradientStart = QPointF(0, 0);
                      grad.gradientEnd = QPointF(1, 1);
                      st.fill = grad;
                      st.stroke = style::Stroke{QColor(60, 60, 120, 230), 2.0f};
                      style::CircleStyle circle;
                      circle.radius = 7.0f;
                      circle.fill.color = QColor(255, 255, 255, 255);
                      circle.stroke.color = QColor(255, 152, 0, 255);
                      st.circle = circle;
                      lyr->setMultiStyleFunction({});
                      lyr->setStyleFunction({});
                      lyr->setStyle(st);
                      setStatus(QStringLiteral("STYLE-02: 已应用线性渐变面填充样式"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击将矢量图层样式替换为红→蓝线性渐变面填充并叠加白色圆点；"
                                 "退出演示恢复图层默认符号样式。"),
                  [this]() { resetVectorLayerStyle(); });

    addDemoButton(s, QStringLiteral("STYLE-02"), QStringLiteral("图标裁切与灰度/反色滤镜"),
                  QStringLiteral("IconStyle crop 精灵表裁切 + grayscale/invert/brightness/contrast 滤镜"),
                  [this]() {
                      using namespace maplite;
                      mapWidget_->map()->removeLayer(QStringLiteral("example-icon"));
                      QImage sprite(64, 32, QImage::Format_ARGB32_Premultiplied);
                      sprite.fill(Qt::transparent);
                      {
                          QPainter sp(&sprite);
                          sp.setRenderHint(QPainter::Antialiasing, true);
                          sp.setPen(Qt::NoPen);
                          sp.setBrush(QColor(229, 57, 53));
                          sp.drawEllipse(QRectF(4, 4, 24, 24));
                          sp.setBrush(QColor(30, 136, 229));
                          sp.drawRoundedRect(QRectF(36, 4, 24, 24), 4, 4);
                          sp.end();
                      }
                      auto* src = new source::VectorSource(mapWidget_);
                      const Coordinate c = proj::fromLonLat(mapWidget_->centerLon(),
                                                           mapWidget_->centerLat());
                      const double d = mapWidget_->map()->view()->resolution() * 70.0;
                      auto f1 = std::make_shared<Feature>(
                          QStringLiteral("icon-crop"),
                          std::make_shared<geom::Point>(Coordinate(c.x - d, c.y)));
                      f1->properties().insert(QStringLiteral("name"),
                                              QStringLiteral("裁切+原色"));
                      auto f2 = std::make_shared<Feature>(
                          QStringLiteral("icon-filter"),
                          std::make_shared<geom::Point>(Coordinate(c.x + d, c.y)));
                      f2->properties().insert(QStringLiteral("name"),
                                              QStringLiteral("裁切+灰度+反色"));
                      src->addFeatures({f1, f2});
                      auto lyr = std::make_shared<layer::VectorLayer>();
                      lyr->setId(QStringLiteral("example-icon"));
                      lyr->setName(QStringLiteral("图标裁切/滤镜示例"));
                      lyr->setSource(src);
                      lyr->setZIndex(18);
                      lyr->setMultiStyleFunction([sprite](const Feature& f, double) {
                          style::StyleList list;
                          style::Style iconStyle;
                          iconStyle.fill.reset();
                          iconStyle.stroke.reset();
                          style::IconStyle icon;
                          icon.image = sprite;
                          icon.scale = 1.4f;
                          if (f.id() == QStringLiteral("icon-crop")) {
                              icon.crop = QRectF(0.0, 0.0, 0.5, 1.0);
                          } else {
                              icon.crop = QRectF(0.5, 0.0, 0.5, 1.0);
                              icon.grayscale = true;
                              icon.invert = true;
                              icon.brightness = 0.25f;
                              icon.contrast = 0.2f;
                          }
                          iconStyle.icon = icon;
                          list.append(iconStyle);
                          style::Style label = demoTextStyle(
                              f.property(QStringLiteral("name")).toString(), 28.0, 12.0f);
                          list.append(label);
                          return list;
                      });
                      mapWidget_->map()->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "STYLE-02: 精灵图裁切（左半/右半）+ 灰度/反色/亮度/对比度滤镜"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在中心左右添加两个示例点：左侧使用精灵图左半原色，右侧裁切右半并应用灰度、反色、"
                                 "亮度与对比度滤镜；退出演示移除该图标示例图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-icon")); });

    // REQ-STYLE-03 标签避让
    addDemoButton(s, QStringLiteral("STYLE-03"), QStringLiteral("注记与标签避让"),
                  QStringLiteral("LabelDeclutterer::layout 按优先级避让重叠标签，并生成密集注记点"),
                  [this]() {
                      using namespace maplite;
                      style::LabelDeclutterer declutter(3.0);
                      const QVector<style::LabelDeclutterer::Entry> candidates = {
                          {QRectF(0, 0, 120, 22), 1.0, QStringLiteral("标签A")},
                          {QRectF(12, 8, 120, 22), 3.0, QStringLiteral("标签B")},
                          {QRectF(180, 0, 120, 22), 2.0, QStringLiteral("标签C")},
                          {QRectF(20, 12, 120, 22), 0.5, QStringLiteral("标签D")},
                          {QRectF(200, 30, 120, 22), 1.0, QStringLiteral("标签E")}};
                      const QVector<QString> kept = declutter.layout(candidates);

                      mapWidget_->map()->removeLayer(QStringLiteral("example-labels"));
                      auto* src = new source::VectorSource(mapWidget_);
                      const Coordinate center = mapWidget_->map()->view()->center();
                      const double res = mapWidget_->map()->view()->resolution();
                      for (int i = 0; i < 16; ++i) {
                          const int col = i % 4;
                          const int row = i / 4;
                          const Coordinate p(
                              center.x + (col - 1.5) * res * 26.0
                                  + ((row % 2) ? res * 8.0 : 0.0),
                              center.y + (row - 1.5) * res * 16.0);
                          auto f = std::make_shared<Feature>(
                              QStringLiteral("label-%1").arg(i),
                              std::make_shared<geom::Point>(p));
                          f->properties().insert(QStringLiteral("name"),
                                                 QStringLiteral("注记 %1").arg(i + 1));
                          src->addFeature(f);
                      }
                      auto lyr = std::make_shared<layer::VectorLayer>();
                      lyr->setId(QStringLiteral("example-labels"));
                      lyr->setName(QStringLiteral("注记避让示例"));
                      lyr->setSource(src);
                      lyr->setZIndex(19);
                      lyr->setStyleFunction([](const Feature& f, double) {
                          style::Style st;
                          st.fill.reset();
                          st.stroke.reset();
                          style::CircleStyle dot;
                          dot.radius = 4.0f;
                          dot.fill = style::Fill{QColor(229, 57, 53)};
                          dot.stroke = style::Stroke{QColor(255, 255, 255), 1.5f};
                          st.circle = dot;
                          style::Style label = demoTextStyle(
                              f.property(QStringLiteral("name")).toString(), -14.0, 11.0f);
                          st.text = label.text;
                          return st;
                      });
                      mapWidget_->map()->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                                    "STYLE-03: 标签避让 layout 保留 %1/%2 个标签（高优先级优先）；"
                                    "地图已添加 16 个密集注记点")
                                    .arg(kept.size())
                                    .arg(candidates.size()));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击运行 LabelDeclutterer 布局示例并在中心添加 16 个密集注记点；"
                                 "结果见状态栏与地图注记，退出演示移除注记示例图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-labels")); });

    // REQ-STYLE-04 Mapbox / MapLibre 样式
    addDemoButton(s, QStringLiteral("STYLE-04"), QStringLiteral("Mapbox/MapLibre 样式矢量瓦片"),
                  QStringLiteral("VectorTileLayer::setMapboxStyleJson 解析 Style v8 fill/line/symbol 图层"),
                  [this]() {
                      using namespace maplite;
                      auto map = mapWidget_->map();
                      map->removeLayer(QStringLiteral("example-mapbox"));
                      auto* src = new source::VectorTileSource(mapWidget_);
                      src->setDiskCacheEnabled(false);
                      src->setUrlTemplate(QStringLiteral("custom://mapbox/{z}/{x}/{y}.pbf"));
                      src->setTileLoadFunction([](const TileCoord&,
                                                  const QString&,
                                                  source::TileLoadCallback cb) {
                          format::MvtLayer water;
                          water.name = QStringLiteral("water");
                          water.extent = 4096;
                          auto poly = std::make_shared<Feature>(
                              QStringLiteral("water-1"),
                              std::make_shared<geom::Polygon>(
                                  QVector<QVector<Coordinate>>{
                                      {Coordinate(300, 2500), Coordinate(1800, 2500),
                                       Coordinate(2400, 3800), Coordinate(600, 3800),
                                       Coordinate(300, 2500)}}));
                          water.features = {poly};

                          format::MvtLayer roads;
                          roads.name = QStringLiteral("roads");
                          roads.extent = 4096;
                          auto road1 = std::make_shared<Feature>(
                              QStringLiteral("road-1"),
                              std::make_shared<geom::LineString>(
                                  QVector<Coordinate>{Coordinate(200, 1200),
                                                      Coordinate(2000, 2000),
                                                      Coordinate(3900, 1400)}));
                          auto road2 = std::make_shared<Feature>(
                              QStringLiteral("road-2"),
                              std::make_shared<geom::LineString>(
                                  QVector<Coordinate>{Coordinate(200, 3000),
                                                      Coordinate(3900, 3000)}));
                          roads.features = {road1, road2};

                          format::MvtLayer places;
                          places.name = QStringLiteral("places");
                          places.extent = 4096;
                          auto p1 = std::make_shared<Feature>(
                              QStringLiteral("place-1"),
                              std::make_shared<geom::Point>(Coordinate(2048, 2048)));
                          p1->properties().insert(QStringLiteral("name"),
                                                  QStringLiteral("Mapbox 样式"));
                          auto p2 = std::make_shared<Feature>(
                              QStringLiteral("place-2"),
                              std::make_shared<geom::Point>(Coordinate(900, 3400)));
                          p2->properties().insert(QStringLiteral("name"),
                                                  QStringLiteral("矢量瓦片"));
                          places.features = {p1, p2};

                          format::MvtTile tile;
                          tile.layers = {water, roads, places};
                          format::MvtFormat fmt;
                          cb(fmt.writeTile(tile, false), QString());
                      });
                      auto lyr = std::make_shared<layer::VectorTileLayer>();
                      lyr->setId(QStringLiteral("example-mapbox"));
                      lyr->setName(QStringLiteral("Mapbox 样式矢量瓦片"));
                      lyr->setSource(src);
                      lyr->setZIndex(14);
                      const QByteArray styleJson = QByteArrayLiteral(R"json({
                        "version": 8,
                        "name": "MapLiteQt Demo Style",
                        "layers": [
                          {"id":"bg","type":"background","paint":{"background-color":"rgb(241,245,249)","background-opacity":0.12}},
                          {"id":"water","type":"fill","source-layer":"water","paint":{"fill-color":"rgb(56,150,220)","fill-opacity":0.45}},
                          {"id":"roads","type":"line","source-layer":"roads","paint":{"line-color":"rgb(249,115,22)","line-width":3}},
                          {"id":"places","type":"symbol","source-layer":"places","layout":{"text-field":"{name}","text-size":14},"paint":{"text-color":"rgb(15,23,42)"}}
                        ]
                      })json");
                      QString error;
                      if (!lyr->setMapboxStyleJson(styleJson, &error)) {
                          setStatus(QStringLiteral("STYLE-04: Mapbox 样式解析失败: %1").arg(error));
                          return;
                      }
                      map->addLayer(lyr);
                      mapboxDemoActive_ = true;
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "STYLE-04: 已添加 Mapbox Style v8 矢量瓦片图层（background/fill/line/symbol）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击添加使用内联 MVT 数据的 Mapbox Style v8 矢量瓦片图层（水体/道路/注记）；"
                                 "缩放查看样式渲染，退出演示移除该样式图层。"),
                  [this]() {
                      removeExampleLayer(QStringLiteral("example-mapbox"));
                      mapboxDemoActive_ = false;
                  });

    // REQ-STYLE-05 自定义要素渲染回调
    addDemoButton(s, QStringLiteral("STYLE-05"), QStringLiteral("自定义要素渲染回调"),
                  QStringLiteral("VectorLayer::setCustomFeatureRenderer 接管要素绘制（中心十字圆圈）"),
                  [this]() {
                      using namespace maplite;
                      auto lyr = std::dynamic_pointer_cast<layer::VectorLayer>(
                          mapWidget_->map()->layerById(QStringLiteral("vectors")));
                      if (!lyr) {
                          return;
                      }
                      lyr->setCustomFeatureRenderer(
                          [](QPainter& p, const Feature&,
                             const render::VectorStyleRenderContext& ctx, double) {
                              const Coordinate center = ctx.origin;
                              QPointF pt;
                              if (render::VectorStyleRenderer::projectPoint(
                                      center, ctx.origin, ctx.mvp, ctx.viewport, &pt)) {
                                  p.setPen(QPen(QColor(0, 188, 212), 2.0));
                                  p.setBrush(Qt::NoBrush);
                                  p.drawEllipse(pt, 18.0, 18.0);
                                  p.drawLine(pt + QPointF(-24, 0), pt + QPointF(24, 0));
                                  p.drawLine(pt + QPointF(0, -24), pt + QPointF(0, 24));
                              }
                          });
                      setStatus(QStringLiteral(
                          "STYLE-05: 已设置自定义要素渲染回调（中心十字圆圈）"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击接管矢量图层要素绘制，在地图中心绘制青色圆圈与十字标记；"
                                 "退出演示清除自定义渲染回调并恢复默认符号样式。"),
                  [this]() { resetVectorLayerStyle(); });

    // REQ-STYLE-06 富文本注记
    addDemoButton(s, QStringLiteral("STYLE-06"), QStringLiteral("富文本注记"),
                  QStringLiteral("RichText::parse + renderToImage 解析 HTML 子集并渲染浮层图片"),
                  [this]() {
                      using namespace maplite;
                      style::TextStyle base;
                      base.fontSize = 15.0f;
                      base.color = Qt::black;
                      const auto spans = style::RichText::parse(
                          QStringLiteral(
                              "<b>富文本</b> <span style=\"color:#d32f2f;font-size:20px\">红色大字</span>"
                              "<br/><i>斜体第二行</i>"),
                          base);
                      const QImage rich = style::RichText::renderToImage(spans, base, 260);
                      auto* lbl = new QLabel(mapWidget_);
                      lbl->setPixmap(QPixmap::fromImage(rich));
                      const Coordinate pos = proj::fromLonLat(mapWidget_->centerLon(),
                                                              mapWidget_->centerLat());
                      mapWidget_->showOverlayPopup(QStringLiteral("example-richtext"), lbl, pos,
                                                   OverlayPositioning::BottomCenter,
                                                   QPointF(0.0, -20.0));
                      setStatus(QStringLiteral("STYLE-06: 富文本浮层已显示"));
                  },
                  QStringLiteral("点击解析 HTML 子集富文本并渲染为浮层图片，以当前中心为锚点弹出；"
                                 "退出演示移除该富文本浮层。"),
                  [this]() {
                      mapWidget_->removeOverlayWidget(QStringLiteral("example-richtext"));
                      mapWidget_->update();
                  });
}
