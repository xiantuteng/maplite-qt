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
#include <QColorDialog>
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
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <cmath>
#include <memory>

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

/** 三维演示退出时用于恢复视图、全局高程与在线地形状态。 */
struct DemoSceneSnapshot {
    maplite::ViewMode mode = maplite::ViewMode::Mode2D;
    double lon = 0.0;
    double lat = 0.0;
    double zoom = 0.0;
    double rotation = 0.0;
    double pitch = 0.0;
    double exag = 1.0;
    bool online = false;
};

/** 几何变换记录：退出编辑演示时恢复原始几何。 */
struct GeometryEditBackup {
    QString featureId;
    std::shared_ptr<maplite::geom::Geometry> geometry;
};

maplite::Coordinate transformCoord(const maplite::Coordinate& c,
                                   const maplite::Coordinate& center,
                                   double cosA, double sinA, double scale,
                                   double dx, double dy)
{
    const double rx = (c.x - center.x) * scale;
    const double ry = (c.y - center.y) * scale;
    return maplite::Coordinate(center.x + rx * cosA - ry * sinA + dx,
                               center.y + rx * sinA + ry * cosA + dy,
                               c.z);
}

std::shared_ptr<maplite::geom::Geometry> transformGeometry(
    const maplite::geom::Geometry& geom,
    const maplite::Coordinate& center,
    double angleRad, double scale, double dx, double dy)
{
    using namespace maplite;
    const double cosA = std::cos(angleRad);
    const double sinA = std::sin(angleRad);
    switch (geom.type()) {
    case GeometryType::Point: {
        const auto& pt = static_cast<const geom::Point&>(geom);
        if (pt.isEmpty()) {
            return std::make_shared<geom::Point>(geom::Point::empty());
        }
        return std::make_shared<geom::Point>(
            transformCoord(pt.coordinate(), center, cosA, sinA, scale, dx, dy));
    }
    case GeometryType::MultiPoint: {
        const auto& mp = static_cast<const geom::MultiPoint&>(geom);
        QVector<Coordinate> out;
        out.reserve(mp.coordinates().size());
        for (const auto& c : mp.coordinates()) {
            out.append(transformCoord(c, center, cosA, sinA, scale, dx, dy));
        }
        return std::make_shared<geom::MultiPoint>(out);
    }
    case GeometryType::LineString: {
        const auto& ls = static_cast<const geom::LineString&>(geom);
        QVector<Coordinate> out;
        out.reserve(ls.coordinates().size());
        for (const auto& c : ls.coordinates()) {
            out.append(transformCoord(c, center, cosA, sinA, scale, dx, dy));
        }
        return std::make_shared<geom::LineString>(out);
    }
    case GeometryType::MultiLineString: {
        const auto& mls = static_cast<const geom::MultiLineString&>(geom);
        QVector<QVector<Coordinate>> out;
        out.reserve(mls.lines().size());
        for (const auto& line : mls.lines()) {
            QVector<Coordinate> nl;
            nl.reserve(line.size());
            for (const auto& c : line) {
                nl.append(transformCoord(c, center, cosA, sinA, scale, dx, dy));
            }
            out.append(nl);
        }
        return std::make_shared<geom::MultiLineString>(out);
    }
    case GeometryType::Polygon: {
        const auto& poly = static_cast<const geom::Polygon&>(geom);
        QVector<QVector<Coordinate>> out;
        out.reserve(poly.rings().size());
        for (const auto& ring : poly.rings()) {
            QVector<Coordinate> nr;
            nr.reserve(ring.size());
            for (const auto& c : ring) {
                nr.append(transformCoord(c, center, cosA, sinA, scale, dx, dy));
            }
            out.append(nr);
        }
        return std::make_shared<geom::Polygon>(out);
    }
    case GeometryType::MultiPolygon: {
        const auto& mp = static_cast<const geom::MultiPolygon&>(geom);
        QVector<QVector<QVector<Coordinate>>> out;
        out.reserve(mp.polygons().size());
        for (const auto& poly : mp.polygons()) {
            QVector<QVector<Coordinate>> np;
            np.reserve(poly.size());
            for (const auto& ring : poly) {
                QVector<Coordinate> nr;
                nr.reserve(ring.size());
                for (const auto& c : ring) {
                    nr.append(transformCoord(c, center, cosA, sinA, scale, dx, dy));
                }
                np.append(nr);
            }
            out.append(np);
        }
        return std::make_shared<geom::MultiPolygon>(out);
    }
    case GeometryType::Circle: {
        const auto& circle = static_cast<const geom::Circle&>(geom);
        return std::make_shared<geom::Circle>(
            transformCoord(circle.center(), center, cosA, sinA, scale, dx, dy),
            circle.radius() * scale);
    }
    default:
        return std::shared_ptr<geom::Geometry>(geom.clone().release());
    }
}

maplite::Coordinate geometryCenter(const maplite::geom::Geometry& geom)
{
    const maplite::Extent ext = geom.extent();
    return maplite::Coordinate((ext.minX + ext.maxX) * 0.5,
                               (ext.minY + ext.maxY) * 0.5);
}

QString geometryTypeLabel(maplite::GeometryType type)
{
    using maplite::GeometryType;
    switch (type) {
    case GeometryType::Point:
    case GeometryType::MultiPoint:
        return QStringLiteral("点");
    case GeometryType::LineString:
    case GeometryType::MultiLineString:
        return QStringLiteral("线");
    case GeometryType::Polygon:
    case GeometryType::MultiPolygon:
        return QStringLiteral("面");
    case GeometryType::Circle:
        return QStringLiteral("圆");
    default:
        return QStringLiteral("几何");
    }
}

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
                          "INT-01: 单击/Shift 加选/Ctrl 切换选择，悬停检测，拖拽框选；退出演示移除交互"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击启用选择/悬停/框选交互：单击要素选择，Shift 追加，Ctrl 切换，拖拽空白区域框选；"
                                 "悬停要素可观察状态栏反馈。"),
                  [removeInteractions]() {
                      removeInteractions(2);
                      removeInteractions(3);
                      removeInteractions(4);
                  },
                  QStringLiteral("interaction"));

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
                          "INT-02: 拖拽要素顶点修改（开启吸附）；先点空白处再拖要素平移；退出演示移除交互"));
                  },
                  QStringLiteral("点击启用修改与平移交互：拖拽已有点/线/面顶点可修改形状（吸附到邻近顶点），"
                                 "先点击空白处再拖拽要素整体平移。"),
                  [removeInteractions]() {
                      removeInteractions(5);
                      removeInteractions(6);
                  },
                  QStringLiteral("interaction"));

    // EDIT-01 图形编辑工作台（创建可编辑点/线/面/圆并开启拖拽编辑）
    addDemoButton(s, QStringLiteral("EDIT-01"),
                  QStringLiteral("图形编辑工作台（可编辑点/线/面/圆）"),
                  QStringLiteral("创建示例点/线/面/圆，启用 Modify + Translate 并实时输出编辑事件"),
                  [this, removeInteractions]() {
                      using namespace maplite;
                      removeDemoFeatures(QStringLiteral("EDIT-01"));
                      removeInteractions(5);
                      removeInteractions(6);
                      auto* src = mapWidget_->demoVectorSource();
                      if (!src) {
                          return;
                      }
                      const Coordinate c = mapWidget_->map()->view()->center();
                      const double res = mapWidget_->map()->view()->resolution();
                      const double u = res * 45.0;

                      auto fPt = std::make_shared<Feature>(
                          QStringLiteral("edit-demo-point"),
                          std::make_shared<geom::Point>(Coordinate(c.x - u * 2.2, c.y)));
                      fPt->properties().insert(QStringLiteral("name"), QStringLiteral("编辑点"));
                      fPt->properties().insert(QStringLiteral("example"), QStringLiteral("EDIT-01"));

                      auto fLine = std::make_shared<Feature>(
                          QStringLiteral("edit-demo-line"),
                          std::make_shared<geom::LineString>(QVector<Coordinate>{
                              Coordinate(c.x - u * 1.4, c.y + u * 1.1),
                              Coordinate(c.x - u * 0.2, c.y + u * 1.7),
                              Coordinate(c.x + u * 1.0, c.y + u * 0.9)}));
                      fLine->properties().insert(QStringLiteral("name"), QStringLiteral("编辑线"));
                      fLine->properties().insert(QStringLiteral("example"), QStringLiteral("EDIT-01"));

                      auto fPoly = std::make_shared<Feature>(
                          QStringLiteral("edit-demo-poly"),
                          std::make_shared<geom::Polygon>(QVector<QVector<Coordinate>>{{
                              Coordinate(c.x - u * 1.2, c.y - u * 0.3),
                              Coordinate(c.x + u * 0.4, c.y - u * 0.3),
                              Coordinate(c.x + u * 0.7, c.y - u * 1.5),
                              Coordinate(c.x - u * 0.9, c.y - u * 1.6),
                              Coordinate(c.x - u * 1.2, c.y - u * 0.3)}}));
                      fPoly->properties().insert(QStringLiteral("name"), QStringLiteral("编辑面"));
                      fPoly->properties().insert(QStringLiteral("example"), QStringLiteral("EDIT-01"));

                      auto fCircle = std::make_shared<Feature>(
                          QStringLiteral("edit-demo-circle"),
                          std::make_shared<geom::Circle>(Coordinate(c.x + u * 2.1, c.y - u * 0.2),
                                                         u * 0.75));
                      fCircle->properties().insert(QStringLiteral("name"), QStringLiteral("编辑圆"));
                      fCircle->properties().insert(QStringLiteral("example"), QStringLiteral("EDIT-01"));

                      src->addFeatures({fPt, fLine, fPoly, fCircle});

                      // 设置醒目的编辑示例样式
                      {
                          style::Style st;
                          st.fill.reset();
                          st.stroke.reset();
                          style::CircleStyle dot;
                          dot.radius = 9.0f;
                          dot.fill = style::Fill{QColor(239, 68, 68, 240)};
                          dot.stroke = style::Stroke{Qt::white, 2.2f};
                          st.circle = dot;
                          src->setFeatureStyle(fPt->id(), st);
                      }
                      {
                          style::Style st;
                          st.fill.reset();
                          style::Stroke stroke;
                          stroke.color = QColor(14, 165, 233, 245);
                          stroke.width = 4.0f;
                          st.stroke = stroke;
                          src->setFeatureStyle(fLine->id(), st);
                      }
                      {
                          style::Style st;
                          st.fill = style::Fill{QColor(34, 197, 94, 95)};
                          style::Stroke stroke;
                          stroke.color = QColor(21, 128, 61, 240);
                          stroke.width = 2.6f;
                          st.stroke = stroke;
                          src->setFeatureStyle(fPoly->id(), st);
                      }
                      {
                          style::Style st;
                          st.fill = style::Fill{QColor(168, 85, 247, 85)};
                          style::Stroke stroke;
                          stroke.color = QColor(126, 34, 206, 240);
                          stroke.width = 2.5f;
                          stroke.lineDash = {8.0f, 5.0f};
                          st.stroke = stroke;
                          src->setFeatureStyle(fCircle->id(), st);
                      }

                      selectedFeature_ = fPoly;
                      if (selectedFeatureLabel_) {
                          selectedFeatureLabel_->setText(QStringLiteral("选中: 编辑面"));
                      }

                      auto modify = std::make_shared<ModifyInteraction>(src);
                      modify->setTolerancePx(12.0);
                      modify->setSnapSource(src);
                      modify->setSnapTolerancePx(12.0);
                      connect(modify.get(), &ModifyInteraction::modifyStart, this,
                              [this](const QString& id) {
                                  setStatus(QStringLiteral("EDIT-01: 开始拖拽顶点 · %1").arg(id));
                                  mapWidget_->update();
                              });
                      connect(modify.get(), &ModifyInteraction::modifyEnd, this,
                              [this](const QString& id) {
                                  setStatus(QStringLiteral("EDIT-01: 完成顶点修改 · %1").arg(id));
                                  mapWidget_->update();
                              });
                      mapWidget_->map()->addInteraction(modify);

                      auto translate = std::make_shared<TranslateInteraction>(src);
                      translate->setTolerancePx(12.0);
                      connect(translate.get(), &TranslateInteraction::translateStart, this,
                              [this](const QString& id) {
                                  setStatus(QStringLiteral("EDIT-01: 开始整体平移 · %1").arg(id));
                              });
                      connect(translate.get(), &TranslateInteraction::translateEnd, this,
                              [this](const QString& id) {
                                  setStatus(QStringLiteral("EDIT-01: 完成整体平移 · %1").arg(id));
                              });
                      mapWidget_->map()->addInteraction(translate);

                      setStatus(QStringLiteral(
                          "EDIT-01: 拖白底蓝边圆点移动顶点（橙色高亮，支持吸附）；"
                          "拖边中点「+」新增顶点；右键或 Alt+左键点击顶点删除；拖非顶点区域整体平移"));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击在当前视图中心创建「编辑点、编辑线、编辑面、编辑圆」并开启顶点编辑与平移："
                                 "1) 拖白底蓝边圆点移动单个顶点/圆心（支持吸附）；"
                                 "2) 拖边中点小蓝「+」插入新顶点；"
                                 "3) 右键或 Alt+左键点击顶点删除（折线至少保留 2 点、多边形至少保留 3 点）；"
                                 "4) 拖图形内部/非顶点边线整体平移。"),
                  [this, removeInteractions]() {
                      removeInteractions(5);
                      removeInteractions(6);
                      removeDemoFeatures(QStringLiteral("EDIT-01"));
                      if (selectedFeature_
                          && selectedFeature_->id().startsWith(QStringLiteral("edit-demo-"))) {
                          selectedFeature_.reset();
                          if (selectedFeatureLabel_) {
                              selectedFeatureLabel_->setText(QStringLiteral("选中: 无"));
                          }
                      }
                  },
                  QStringLiteral("interaction"));

    // 辅助：获取待编辑要素（优先 selectedFeature_，否则自动选取第一个可编辑要素）
    auto ensureSelectedFeature = [this]() -> std::shared_ptr<Feature> {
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

    // EDIT-02 选中图形旋转
    auto rotateBackups = std::make_shared<QVector<GeometryEditBackup>>();
    addDemoButton(s, QStringLiteral("EDIT-02"), QStringLiteral("编辑选中图形：绕中心旋转 15°"),
                  QStringLiteral("对选中线/面要素绕外接框中心旋转 15°，退出可恢复原状"),
                  [this, ensureSelectedFeature, rotateBackups]() {
                      using namespace maplite;
                      auto feat = ensureSelectedFeature();
                      auto* src = mapWidget_->demoVectorSource();
                      if (!feat || !feat->geometry() || !src) {
                          setStatus(QStringLiteral("EDIT-02: 请先在地图上选择一个要素"));
                          return;
                      }
                      const GeometryType gt = feat->geometry()->type();
                      if (gt == GeometryType::Point || gt == GeometryType::Circle) {
                          setStatus(QStringLiteral("EDIT-02: 点/圆旋转后几何不变，请先选中线或面要素"));
                          return;
                      }
                      bool backedUp = false;
                      for (const auto& b : *rotateBackups) {
                          if (b.featureId == feat->id()) {
                              backedUp = true;
                              break;
                          }
                      }
                      if (!backedUp) {
                          rotateBackups->append(
                              GeometryEditBackup{feat->id(),
                                                 std::shared_ptr<geom::Geometry>(
                                                     feat->geometry()->clone().release())});
                      }
                      const Coordinate center = geometryCenter(*feat->geometry());
                      const double rad = 15.0 * 3.14159265358979323846 / 180.0;
                      feat->setGeometry(transformGeometry(*feat->geometry(), center, rad, 1.0, 0.0, 0.0));
                      src->notifyFeatureChanged(feat->id());
                      setStatus(QStringLiteral("EDIT-02: 已将%1要素「%2」绕中心旋转 15°")
                                    .arg(geometryTypeLabel(gt), feat->id()));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击将当前选中（未选中时自动选取示例面/首个要素）的线或面要素绕其中心旋转 15°；"
                                 "可连续点击叠加旋转，点击「退出演示」恢复旋转前的原始几何。"),
                  [this, rotateBackups]() {
                      auto* src = mapWidget_->demoVectorSource();
                      if (src) {
                          for (const auto& b : *rotateBackups) {
                              if (auto f = src->featureById(b.featureId)) {
                                  f->setGeometry(b.geometry);
                                  src->notifyFeatureChanged(b.featureId);
                              }
                          }
                      }
                      rotateBackups->clear();
                      mapWidget_->update();
                  });

    // EDIT-03 选中图形缩放
    auto scaleBackups = std::make_shared<QVector<GeometryEditBackup>>();
    addDemoButton(s, QStringLiteral("EDIT-03"), QStringLiteral("编辑选中图形：缩放 1.25×"),
                  QStringLiteral("对选中线/面/圆要素绕中心放大 1.25 倍，退出可恢复原状"),
                  [this, ensureSelectedFeature, scaleBackups]() {
                      using namespace maplite;
                      auto feat = ensureSelectedFeature();
                      auto* src = mapWidget_->demoVectorSource();
                      if (!feat || !feat->geometry() || !src) {
                          setStatus(QStringLiteral("EDIT-03: 请先在地图上选择一个要素"));
                          return;
                      }
                      const GeometryType gt = feat->geometry()->type();
                      if (gt == GeometryType::Point) {
                          setStatus(QStringLiteral("EDIT-03: 单点无尺寸可缩放，请先选中线/面/圆要素"));
                          return;
                      }
                      bool backedUp = false;
                      for (const auto& b : *scaleBackups) {
                          if (b.featureId == feat->id()) {
                              backedUp = true;
                              break;
                          }
                      }
                      if (!backedUp) {
                          scaleBackups->append(
                              GeometryEditBackup{feat->id(),
                                                 std::shared_ptr<geom::Geometry>(
                                                     feat->geometry()->clone().release())});
                      }
                      const Coordinate center = geometryCenter(*feat->geometry());
                      feat->setGeometry(transformGeometry(*feat->geometry(), center, 0.0, 1.25, 0.0, 0.0));
                      src->notifyFeatureChanged(feat->id());
                      setStatus(QStringLiteral("EDIT-03: 已将%1要素「%2」绕中心放大 1.25×")
                                    .arg(geometryTypeLabel(gt), feat->id()));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击将当前选中（未选中时自动选取示例面/首个要素）的线/面/圆要素绕中心放大 1.25×；"
                                 "可连续点击继续放大，点击「退出演示」恢复缩放前的原始几何。"),
                  [this, scaleBackups]() {
                      auto* src = mapWidget_->demoVectorSource();
                      if (src) {
                          for (const auto& b : *scaleBackups) {
                              if (auto f = src->featureById(b.featureId)) {
                                  f->setGeometry(b.geometry);
                                  src->notifyFeatureChanged(b.featureId);
                              }
                          }
                      }
                      scaleBackups->clear();
                      mapWidget_->update();
                  });

    // EDIT-04 复制选中图形
    auto copyIds = std::make_shared<QStringList>();
    auto copySeq = std::make_shared<int>(0);
    addDemoButton(s, QStringLiteral("EDIT-04"), QStringLiteral("编辑选中图形：复制偏移副本"),
                  QStringLiteral("克隆选中要素并偏移 40px 添加到矢量源，退出移除副本"),
                  [this, ensureSelectedFeature, copyIds, copySeq]() {
                      using namespace maplite;
                      auto feat = ensureSelectedFeature();
                      auto* src = mapWidget_->demoVectorSource();
                      if (!feat || !feat->geometry() || !src) {
                          setStatus(QStringLiteral("EDIT-04: 请先在地图上选择一个要素"));
                          return;
                      }
                      const double delta = mapWidget_->map()->view()->resolution() * 40.0;
                      const QString newId = QStringLiteral("edit-copy-%1").arg(++(*copySeq));
                      const Coordinate c = geometryCenter(*feat->geometry());
                      auto newGeom = transformGeometry(*feat->geometry(), c, 0.0, 1.0, delta, -delta * 0.6);
                      auto copy = std::make_shared<Feature>(newId, newGeom);
                      copy->properties() = feat->properties();
                      const QString baseName = feat->property(QStringLiteral("name")).toString();
                      const QString copyName = (baseName.isEmpty() ? feat->id() : baseName)
                                               + QStringLiteral(" 副本");
                      copy->properties().insert(QStringLiteral("name"), copyName);
                      copy->properties().insert(QStringLiteral("example"), QStringLiteral("EDIT-04"));
                      if (feat->styles()) {
                          copy->setStyles(*feat->styles());
                      }
                      src->addFeature(copy);
                      copyIds->append(newId);
                      selectedFeature_ = copy;
                      if (selectedFeatureLabel_) {
                          selectedFeatureLabel_->setText(QStringLiteral("选中: %1").arg(copyName));
                      }
                      setStatus(QStringLiteral("EDIT-04: 已复制生成「%1」（%2）并自动选中")
                                    .arg(copyName, newId));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击将当前选中要素克隆并向右下方偏移添加为新副本，同时保留其样式与属性；"
                                 "退出演示删除本次创建的所有副本。"),
                  [this, copyIds]() {
                      auto* src = mapWidget_->demoVectorSource();
                      if (src) {
                          for (const QString& id : *copyIds) {
                              src->removeFeature(id);
                              if (selectedFeature_ && selectedFeature_->id() == id) {
                                  selectedFeature_.reset();
                              }
                          }
                      }
                      copyIds->clear();
                      if (!selectedFeature_ && selectedFeatureLabel_) {
                          selectedFeatureLabel_->setText(QStringLiteral("选中: 无"));
                      }
                      mapWidget_->update();
                  });

    // EDIT-05 删除选中图形（退出时恢复）
    auto deletedFeatures = std::make_shared<QVector<std::shared_ptr<Feature>>>();
    addDemoButton(s, QStringLiteral("EDIT-05"), QStringLiteral("编辑选中图形：删除选中要素"),
                  QStringLiteral("从矢量源移除当前选中要素，点击「退出演示」可撤销恢复"),
                  [this, ensureSelectedFeature, deletedFeatures]() {
                      auto* src = mapWidget_->demoVectorSource();
                      auto feat = ensureSelectedFeature();
                      if (!src || !feat) {
                          setStatus(QStringLiteral("EDIT-05: 当前没有可删除的选中要素"));
                          return;
                      }
                      const QString id = feat->id();
                      const QString name = feat->property(QStringLiteral("name")).toString();
                      deletedFeatures->append(feat);
                      src->removeFeature(id);
                      selectedFeature_.reset();
                      if (selectedFeatureLabel_) {
                          selectedFeatureLabel_->setText(QStringLiteral("选中: 无"));
                      }
                      setStatus(QStringLiteral("EDIT-05: 已删除要素「%1」（%2）；点击「退出演示」可撤销恢复")
                                    .arg(name.isEmpty() ? id : name, id));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击删除当前选中的地图要素；点击「退出演示」可撤销删除并恢复要素。"),
                  [this, deletedFeatures]() {
                      auto* src = mapWidget_->demoVectorSource();
                      if (src) {
                          for (const auto& f : *deletedFeatures) {
                              if (f && !src->featureById(f->id())) {
                                  src->addFeature(f);
                                  selectedFeature_ = f;
                              }
                          }
                      }
                      if (selectedFeature_ && selectedFeatureLabel_) {
                          const QString name =
                              selectedFeature_->property(QStringLiteral("name")).toString();
                          selectedFeatureLabel_->setText(
                              QStringLiteral("选中: %1")
                                  .arg(name.isEmpty() ? selectedFeature_->id() : name));
                      }
                      deletedFeatures->clear();
                      mapWidget_->update();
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
        auto* navHint = new QLabel(
            QStringLiteral("用法：勾选/取消即时生效并影响主图导航；点击下方「恢复默认导航配置」可一键恢复全部默认值。"),
            this);
        navHint->setObjectName(QStringLiteral("panelHint"));
        navHint->setWordWrap(true);
        s->layout->addWidget(navHint);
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
                  },
                  QStringLiteral("点击将拖拽平移/旋转、滚轮缩放、双击缩放、键盘导航与惯性滑动全部恢复为默认启用；"
                                 "也可用于退出上方自定义导航开关。"));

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
                                    "IGC/OSM/WKT 文件拖入地图；点击「隐藏定位标记并重置朝向」或退出演示关闭")
                                    .arg(heading, 0, 'f', 0));
                  },
                  QStringLiteral("每次点击在 0°/45°/90°/180° 间切换设备朝向并在当前中心显示定位标记；"
                                 "也可将 GeoJSON/KML/GPX/IGC/OSM/WKT 文件拖入地图测试加载。"),
                  [this]() {
                      mapWidget_->updateGeolocation(0.0, 0.0, 0.0, 0.0, false);
                      mapWidget_->setDeviceOrientation(0.0);
                  },
                  QStringLiteral("INT-04"));
    addDemoButton(s, QStringLiteral("INT-04"), QStringLiteral("隐藏定位标记并重置朝向"),
                  QStringLiteral("隐藏 Geolocation Overlay 并恢复地图朝向"),
                  [this]() {
                      mapWidget_->updateGeolocation(0.0, 0.0, 0.0, 0.0, false);
                      mapWidget_->setDeviceOrientation(0.0);
                      setStatus(QStringLiteral("INT-04: 已隐藏定位标记并重置设备朝向"));
                  },
                  QStringLiteral("点击隐藏定位标记并将设备朝向/地图旋转重置为 0°；用于退出「定位标记与设备朝向」演示。"),
                  {},
                  QStringLiteral("INT-04"));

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
                          "INT-05: 单击地图加点测距，双击或回车完成，Esc 取消当前草图；退出演示移除测量交互"));
                  },
                  QStringLiteral("点击启用测距交互：单击地图依次加点并移动预览，双击或回车完成（结果写入矢量源与状态栏），"
                                 "Backspace 撤销上一点，Esc 取消当前草图。"),
                  [removeInteractions]() { removeInteractions(1); },
                  QStringLiteral("interaction"));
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
                          "INT-05: 单击地图加点测面积，双击或回车完成，Esc 取消当前草图；退出演示移除测量交互"));
                  },
                  QStringLiteral("点击启用面积测量交互：单击地图依次加点并移动预览，双击或回车完成（结果写入矢量源与状态栏），"
                                 "Backspace 撤销上一点，Esc 取消当前草图。"),
                  [removeInteractions]() { removeInteractions(1); },
                  QStringLiteral("interaction"));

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
                              "INT-06: 已启用自定义命中测试（点要素按 3 倍容差命中，其他几何暂不命中）；"
                              "再次点击或退出演示恢复默认"));
                      }
                      mapWidget_->update();
                  },
                  QStringLiteral("点击启用/关闭自定义命中测试：启用后仅点要素按 3 倍容差命中；"
                                 "点击地图上的点要素验证，或点击「退出演示」恢复默认命中测试。"),
                  [this]() {
                      auto lyr = std::dynamic_pointer_cast<layer::VectorLayer>(
                          mapWidget_->map()->layerById(QStringLiteral("vectors")));
                      if (lyr) {
                          lyr->setCustomHitTest({});
                      }
                      customHitActive_ = false;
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
                          "INT-06: 已添加自定义交互（DemoClickInteraction），单击地图任意位置触发；"
                          "再次点击按钮或退出演示移除"));
                  },
                  QStringLiteral("点击添加继承 Interaction 的 DemoClickInteraction；在地图任意位置单击（位移 ≤ 6px）"
                                 "会弹出经纬度浮层；再次点击按钮或点击「退出演示」移除该交互。"),
                  [removeInteractions]() { removeInteractions(7); },
                  QStringLiteral("interaction"));
}

void MainWindow::addControlDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("控件与浮层"));

    auto removeBuiltinControls = [this]() {
        const QStringList ids = {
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
        return removed;
    };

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
                  },
                  QStringLiteral("点击在地图右下角显示缩放滑块与比例尺、右上角显示「示例按钮」自定义控件；"
                                 "可拖动滑块或点击按钮体验，退出演示移除这三项控件。"),
                  [this]() {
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
                      if (QWidget* w = mapWidget_->controlWidget(QStringLiteral("example-btn"))) {
                          mapWidget_->removeControlWidget(w);
                      }
                  },
                  QStringLiteral("ui-controls"));

    addDemoButton(s, QStringLiteral("UI-01"), QStringLiteral("移除内置控件"),
                  QStringLiteral("removeControlWidget / removeZoomSliderControl / removeScaleLineControl"),
                  [this, removeBuiltinControls]() {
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
                      int removed = removeBuiltinControls();
                      if (QWidget* w = mapWidget_->controlWidget(QStringLiteral("example-btn"))) {
                          if (mapWidget_->removeControlWidget(w)) {
                              ++removed;
                          }
                      }
                      setStatus(QStringLiteral(
                                    "UI-01: 已移除缩放滑块、比例尺与 %1 个内置/自定义控件")
                                    .arg(removed));
                  },
                  QStringLiteral("点击移除缩放滑块、比例尺、示例按钮以及旋转/坐标/版权/图例/鹰眼/全屏等所有内置控件；"
                                 "用于一键退出控件相关演示。"),
                  {},
                  QStringLiteral("ui-controls"));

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
                  },
                  QStringLiteral("点击在地图各角添加旋转指北、鼠标坐标、版权标注、鹰眼图、图例与全屏按钮控件；"
                                 "移动鼠标/缩放地图查看联动，退出演示移除这六个内置控件。"),
                  [this, removeBuiltinControls]() { removeBuiltinControls(); });

    addDemoButton(s, QStringLiteral("UI-02"), QStringLiteral("全屏切换"),
                  QStringLiteral("toggleFullScreen / isMapFullScreen 切换全屏"),
                  [this]() {
                      mapWidget_->toggleFullScreen();
                      setStatus(mapWidget_->isMapFullScreen()
                                    ? QStringLiteral("UI-02: 已进入全屏（再次点击或退出演示返回）")
                                    : QStringLiteral("UI-02: 已退出全屏"));
                  },
                  QStringLiteral("点击切换地图全屏：进入全屏后再次点击本按钮或点击「退出演示」返回窗口模式。"),
                  [this]() {
                      if (mapWidget_->isMapFullScreen()) {
                          mapWidget_->toggleFullScreen();
                      }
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
                  },
                  QStringLiteral("点击在当前中心显示地理坐标锚定弹窗与 3 秒自动隐藏的悬停提示；"
                                 "拖动/缩放地图观察浮层跟随锚点，退出演示移除这两个浮层。"),
                  [this]() {
                      mapWidget_->removeOverlayWidget(QStringLiteral("example-popup"));
                      mapWidget_->removeOverlayWidget(QStringLiteral("example-tip"));
                      mapWidget_->update();
                  },
                  QStringLiteral("overlays"));

    addDemoButton(s, QStringLiteral("UI-03"), QStringLiteral("清除所有浮层"),
                  QStringLiteral("removeOverlayWidget 移除当前全部 Overlay 浮层"),
                  [this]() {
                      const QStringList ids = mapWidget_->overlayWidgetIds();
                      for (const QString& id : ids) {
                          mapWidget_->removeOverlayWidget(id);
                      }
                      mapWidget_->updateGeolocation(0.0, 0.0, 0.0, 0.0, false);
                      setStatus(QStringLiteral("UI-03: 已清除 %1 个浮层").arg(ids.size()));
                  },
                  QStringLiteral("点击移除当前地图上的全部 Overlay 浮层（弹窗、悬停提示、自定义点击浮层、富文本等），"
                                 "同时隐藏定位标记；用于一键清理浮层。"),
                  {},
                  QStringLiteral("overlays"));

    // REQ-UI-04 多图联动
    auto syncDialog = std::make_shared<QPointer<QDialog>>();
    addDemoButton(s, QStringLiteral("UI-04"), QStringLiteral("双图联动示例"),
                  QStringLiteral("MapSyncGroup 同步主图与副图 center/zoom/rotation/pitch/mode/projection"),
                  [this, syncDialog]() {
                      using namespace maplite;
                      if (*syncDialog) {
                          syncDialog->data()->raise();
                          syncDialog->data()->activateWindow();
                          setStatus(QStringLiteral("UI-04: 联动副图窗口已存在，拖动/缩放主图同步副图"));
                          return;
                      }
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
                      *syncDialog = dlg;
                      dlg->show();
                      setStatus(QStringLiteral(
                          "UI-04: 已打开联动副图，拖动/缩放主图将同步副图；关闭窗口或退出演示结束"));
                  },
                  QStringLiteral("点击打开 520×380 联动副图窗口；拖动、缩放、旋转主图观察副图同步，"
                                 "直接关闭副图窗口或点击「退出演示」关闭联动窗口。"),
                  [syncDialog]() {
                      if (*syncDialog) {
                          (*syncDialog)->close();
                          syncDialog->clear();
                      }
                  });

    // REQ-UI-05 无障碍
    addDemoButton(s, QStringLiteral("UI-05"), QStringLiteral("无障碍摘要播报"),
                  QStringLiteral("accessibleSummary 输出视图/图层/要素摘要，供读屏播报"),
                  [this]() {
                      setStatus(QStringLiteral("UI-05: %1").arg(mapWidget_->accessibleSummary()));
                  },
                  QStringLiteral("点击生成当前投影/缩放/中心/图层数/要素数/比例尺的无障碍摘要并显示在状态栏；"
                                 "纯查询演示无需退出。"));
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
                  },
                  QStringLiteral("点击将当前地图按 2 倍像素比导出 PNG 并按 A4 导出 PDF 到临时目录，"
                                 "状态栏会显示文件路径；纯导出演示无需退出。"));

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
                  },
                  QStringLiteral("点击按 1:300000 比例尺、96 DPI 自动计算像素尺寸并导出 PNG 到临时目录，"
                                 "状态栏显示路径与地面分辨率；纯导出演示无需退出。"));

    // REQ-EXP-02 状态 / 书签 / 链接
    addDemoButton(s, QStringLiteral("EXP-02"), QStringLiteral("保存视角书签"),
                  QStringLiteral("addBookmark 保存当前视角为命名书签"),
                  [this]() {
                      const bool ok = mapWidget_->addBookmark(QStringLiteral("示例书签"));
                      setStatus(ok ? QStringLiteral("EXP-02: 已保存视角书签「示例书签」")
                                   : QStringLiteral("EXP-02: 书签保存失败"));
                  },
                  QStringLiteral("点击将当前视角保存为命名书签「示例书签」；随后可移动地图并点击「恢复视角书签」验证。"),
                  [this]() { mapWidget_->removeBookmark(QStringLiteral("示例书签")); });
    addDemoButton(s, QStringLiteral("EXP-02"), QStringLiteral("恢复视角书签"),
                  QStringLiteral("gotoBookmark 恢复命名视角书签"),
                  [this]() {
                      const bool ok = mapWidget_->gotoBookmark(QStringLiteral("示例书签"));
                      setStatus(ok ? QStringLiteral("EXP-02: 已恢复视角书签")
                                   : QStringLiteral("EXP-02: 未找到视角书签"));
                  },
                  QStringLiteral("点击跳转到已保存的「示例书签」视角；需先执行「保存视角书签」，"
                                 "否则状态栏提示未找到；纯跳转操作无需退出。"));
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
                  },
                  QStringLiteral("点击将当前视图状态编码为 URL 查询参数并复制到剪贴板，同时往返恢复验证，"
                                 "结果见状态栏；纯接口演示无需退出。"));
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
                  },
                  QStringLiteral("点击演示 saveState/restoreState 往返（短暂跳转后恢复）以及书签保存/加载/跳转流程，"
                                 "结果见状态栏；退出演示移除新增的「持久化书签」。"),
                  [this]() { mapWidget_->removeBookmark(QStringLiteral("持久化书签")); });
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

    auto captureScene = [this]() {
        auto snap = std::make_shared<DemoSceneSnapshot>();
        snap->mode = mapWidget_->viewMode();
        snap->lon = mapWidget_->centerLon();
        snap->lat = mapWidget_->centerLat();
        snap->zoom = mapWidget_->zoom();
        snap->rotation = mapWidget_->rotationDeg();
        snap->pitch = mapWidget_->pitchDeg();
        snap->exag = mapWidget_->verticalExaggeration();
        snap->online = mapWidget_->onlineTerrainEnabled();
        return snap;
    };
    auto restoreScene = [this](const std::shared_ptr<DemoSceneSnapshot>& snap) {
        if (!snap) {
            return;
        }
        mapWidget_->stopAnimations();
        mapWidget_->clear3DTiles();
        mapWidget_->setVerticalExaggeration(snap->exag);
        if (exagCombo_) {
            const QSignalBlocker blocker(exagCombo_);
            for (int i = 0; i < exagCombo_->count(); ++i) {
                if (std::abs(exagCombo_->itemData(i).toDouble() - snap->exag) < 1e-6) {
                    exagCombo_->setCurrentIndex(i);
                    break;
                }
            }
        }
        mapWidget_->setOnlineTerrainEnabled(snap->online);
        mapWidget_->setViewMode(snap->mode);
        mapWidget_->setCenterLon(snap->lon);
        mapWidget_->setCenterLat(snap->lat);
        mapWidget_->setZoom(snap->zoom);
        mapWidget_->setRotationDeg(snap->rotation);
        mapWidget_->setPitchDeg(snap->pitch);
        refreshLayerPanel();
        mapWidget_->update();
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
    auto terrainWasOnline = std::make_shared<bool>(true);
    auto terrainCaptured = std::make_shared<bool>(false);
    auto captureTerrainState = [this, terrainWasOnline, terrainCaptured]() {
        if (!*terrainCaptured) {
            *terrainWasOnline = mapWidget_->onlineTerrainEnabled();
            *terrainCaptured = true;
        }
    };
    auto exitTerrainDemo = [this, terrainWasOnline, terrainCaptured]() {
        if (!*terrainCaptured) {
            return;
        }
        *terrainCaptured = false;
        if (*terrainWasOnline) {
            mapWidget_->setOnlineTerrainEnabled(true);
        } else {
            mapWidget_->clearTerrain();
        }
        refreshLayerPanel();
        mapWidget_->update();
    };
    addDemoButton(s, QStringLiteral("3D-TERRAIN"), QStringLiteral("加载本地示例地形（DEM）"),
                  QStringLiteral("loadTerrainFile 加载 assets/terrain/demo_mountain.asc 并参与 2D/3D 渲染"),
                  [this, captureTerrainState]() {
                      captureTerrainState();
                      const QString path =
                          demoAssetPath(QStringLiteral("terrain/demo_mountain.asc"));
                      const bool ok = mapWidget_->loadTerrainFile(path);
                      if (!ok) {
                          setStatus(QStringLiteral("3D-TERRAIN: 地形加载失败 %1").arg(path));
                      }
                  },
                  QStringLiteral("点击加载本地示例高山 DEM（demo_mountain.asc），可切换 2D/3D 或「切换地形渲染模式」查看起伏；"
                                 "退出演示恢复演示前的在线高程/无地形状态。"),
                  exitTerrainDemo,
                  QStringLiteral("terrain"));
    addDemoButton(s, QStringLiteral("3D-TERRAIN"), QStringLiteral("选择地形文件..."),
                  QStringLiteral("文件对话框选择 DEM ASCII Grid (.asc) 加载"),
                  [this, captureTerrainState]() {
                      captureTerrainState();
                      onLoadTerrain();
                  },
                  QStringLiteral("点击打开文件对话框选择本地 DEM ASCII Grid (.asc) 地形并加载；"
                                 "加载后可切换 3D 查看，退出演示恢复演示前的地形状态。"),
                  exitTerrainDemo,
                  QStringLiteral("terrain"));
    auto previousTerrainMode = std::make_shared<int>(
        static_cast<int>(maplite::TerrainRenderMode::ImageryDrape));
    auto terrainModeCaptured = std::make_shared<bool>(false);
    addDemoButton(s, QStringLiteral("3D-TERRAIN"), QStringLiteral("切换地形渲染模式"),
                  QStringLiteral("TerrainLayer::setRenderMode 在影像贴地/高程分层/山体阴影间切换"),
                  [this, previousTerrainMode, terrainModeCaptured]() {
                      using namespace maplite;
                      auto terrain = mapWidget_->map()->terrainLayer();
                      if (!terrain || !terrain->terrainSource()
                          || !terrain->terrainSource()->isValid()) {
                          setStatus(QStringLiteral(
                              "3D-TERRAIN: 尚未加载有效地形，请先加载地形或勾选在线高程"));
                          return;
                      }
                      if (!*terrainModeCaptured) {
                          *previousTerrainMode = static_cast<int>(terrain->renderMode());
                          *terrainModeCaptured = true;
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
                  },
                  QStringLiteral("点击在「影像贴地 → 高程分层设色 → 山体阴影」间循环切换地形渲染模式；"
                                 "需先加载地形或勾选在线高程，退出演示恢复进入前的渲染模式。"),
                  [this, previousTerrainMode, terrainModeCaptured]() {
                      if (!*terrainModeCaptured) {
                          return;
                      }
                      *terrainModeCaptured = false;
                      auto terrain = mapWidget_->map()->terrainLayer();
                      if (terrain) {
                          terrain->setRenderMode(
                              static_cast<maplite::TerrainRenderMode>(*previousTerrainMode));
                          mapWidget_->update();
                      }
                  });

    // 模型
    auto addedModelId = std::make_shared<QString>();
    auto previousModelId = std::make_shared<QString>();
    auto prepareModelLoad = [this, addedModelId, previousModelId]() {
        if (addedModelId->isEmpty()) {
            *previousModelId = lastLoadedModelId_;
            return;
        }
        mapWidget_->removeModel(*addedModelId);
        addedModelId->clear();
    };
    auto finishModelLoad = [this, addedModelId, previousModelId]() {
        if (!lastLoadedModelId_.isEmpty() && lastLoadedModelId_ != *previousModelId) {
            *addedModelId = lastLoadedModelId_;
        }
    };
    auto exitModelDemo = [this, addedModelId, previousModelId]() {
        if (!addedModelId->isEmpty()) {
            mapWidget_->removeModel(*addedModelId);
            addedModelId->clear();
        }
        if (!previousModelId->isEmpty()) {
            lastLoadedModelId_ = *previousModelId;
        }
        refreshLayerPanel();
        mapWidget_->update();
    };
    addDemoButton(s, QStringLiteral("3D-MODEL"), QStringLiteral("加载示例三维模型"),
                  QStringLiteral("loadModelFile 加载地标塔 OBJ 模型并贴合地形"),
                  [this, prepareModelLoad, finishModelLoad]() {
                      prepareModelLoad();
                      const bool ok = mapWidget_->loadModelFile(
                          demoAssetPath(QStringLiteral("models/landmark_tower.obj")),
                          mapWidget_->centerLon(), mapWidget_->centerLat());
                      if (!ok) {
                          setStatus(QStringLiteral("3D-MODEL: 模型加载失败"));
                      } else {
                          finishModelLoad();
                      }
                  },
                  QStringLiteral("点击在当前中心再加载一座地标塔 OBJ 模型并贴合地形，可切到 3D 拖动查看或单击拾取；"
                                 "退出演示移除本次加载的模型实例（保留原有模型）。"),
                  exitModelDemo,
                  QStringLiteral("model3d"));
    addDemoButton(s, QStringLiteral("3D-MODEL"), QStringLiteral("选择三维模型..."),
                  QStringLiteral("文件对话框选择 OBJ/GLB/glTF/FBX 模型加载"),
                  [this, prepareModelLoad, finishModelLoad]() {
                      prepareModelLoad();
                      onLoadModel();
                      finishModelLoad();
                  },
                  QStringLiteral("点击打开文件对话框选择本地 OBJ/GLB/glTF/FBX 模型并在当前中心加载；"
                                 "加载后可切到 3D 查看，退出演示移除本次加载的模型实例。"),
                  exitModelDemo,
                  QStringLiteral("model3d"));

    // 3D Tiles
    auto tilesSnapshot = std::make_shared<std::shared_ptr<DemoSceneSnapshot>>();
    auto captureTilesScene = [this, tilesSnapshot, captureScene]() {
        if (!*tilesSnapshot) {
            *tilesSnapshot = captureScene();
        }
    };
    auto exitTilesDemo = [this, tilesSnapshot, restoreScene]() {
        if (!*tilesSnapshot) {
            return;
        }
        restoreScene(*tilesSnapshot);
        tilesSnapshot->reset();
    };
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("加载本地 3D Tiles"),
                  QStringLiteral("load3DTiles 加载 assets/tiles3d/demo/tileset.json 并定位"),
                  [this, resetFor3DTiles, captureTilesScene]() {
                      captureTilesScene();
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
                  },
                  QStringLiteral("点击清除已有 3D Tiles 后加载本地示例建筑 tileset.json，自动定位并俯仰 50° 观察；"
                                 "可用鼠标旋转/缩放，退出演示清除 3D Tiles 并恢复原视图与高程设置。"),
                  exitTilesDemo,
                  QStringLiteral("tiles3d"));
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("选择 tileset.json..."),
                  QStringLiteral("文件对话框选择本地 3D Tiles 目录或 tileset.json"),
                  [this, resetFor3DTiles, flyToLoadedTiles, captureTilesScene]() {
                      const QString path = QFileDialog::getOpenFileName(
                          this, QStringLiteral("选择 tileset.json"),
                          demoAssetPath(QStringLiteral("tiles3d/demo")),
                          QStringLiteral("3D Tiles (tileset.json *.json);;All (*)"));
                      if (path.isEmpty()) {
                          return;
                      }
                      captureTilesScene();
                      mapWidget_->clear3DTiles();
                      resetFor3DTiles();
                      if (mapWidget_->load3DTiles(path)) {
                          flyToLoadedTiles();
                          setStatus(QStringLiteral(
                              "3D-TILES: 正在加载本地 %1").arg(path));
                      }
                  },
                  QStringLiteral("点击打开文件对话框选择本地 tileset.json 或目录，加载后自动定位到根范围中心并俯仰 50°；"
                                 "退出演示清除 3D Tiles 并恢复原视图与高程设置。"),
                  exitTilesDemo,
                  QStringLiteral("tiles3d"));
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("在线 3D Tiles（Cesium 示例）"),
                  QStringLiteral("加载 Cesium Sandcastle 公共示例 tileset 并自动定位"),
                  [this, resetFor3DTiles, captureTilesScene]() {
                      captureTilesScene();
                      mapWidget_->clear3DTiles();
                      resetFor3DTiles();
                      mapWidget_->flyTo(-75.6121, 40.0425, 17.0, 45.0);
                      mapWidget_->setPitchDeg(50.0);
                      const bool ok = mapWidget_->load3DTiles(QStringLiteral(
                          "https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/"
                          "Tileset/tileset.json"));
                      setStatus(ok ? QStringLiteral("3D-TILES: 正在加载在线示例 3D Tiles…")
                                   : QStringLiteral("3D-TILES: 在线 3D Tiles 加载失败"));
                  },
                  QStringLiteral("点击加载 Cesium Sandcastle 公共示例 tileset（在线环境需联网），自动定位并俯仰 50°；"
                                 "退出演示清除 3D Tiles 并恢复原视图与高程设置。"),
                  exitTilesDemo,
                  QStringLiteral("tiles3d"));
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("自定义 URL 与请求头..."),
                  QStringLiteral("输入 tileset.json URL 与 Name: Value 请求头（Authorization/Cookie）"),
                  [this, resetFor3DTiles, flyToLoadedTiles, captureTilesScene]() {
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
                      captureTilesScene();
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
                  },
                  QStringLiteral("点击依次输入 tileset.json URL 与每行一个 Name: Value 请求头（可留空，也可用环境变量 "
                                 "MLQT_TILES3D_HEADERS）；加载后自动定位，退出演示清除 3D Tiles 并恢复原视图。"),
                  exitTilesDemo,
                  QStringLiteral("tiles3d"));
    addDemoButton(s, QStringLiteral("3D-TILES"), QStringLiteral("清除所有 3D Tiles"),
                  QStringLiteral("clear3DTiles 移除全部 3D Tiles 图层并释放数据源"),
                  [this]() {
                      mapWidget_->clear3DTiles();
                      refreshLayerPanel();
                      setStatus(QStringLiteral("3D-TILES: 已清除所有 3D Tiles 图层"));
                  },
                  QStringLiteral("点击移除地图上全部 3D Tiles 图层并释放数据源；用于立即退出 3D Tiles 演示内容。"),
                  {},
                  QStringLiteral("tiles3d"));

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
        auto* starHint = new QLabel(
            QStringLiteral("用法：勾选即时切换星空/星系交互（仅 3D 地球模式可见）；点击下方按钮进入 3D 星空，"
                           "退出演示恢复进入前的模式、俯仰角与勾选状态。"),
            this);
        starHint->setObjectName(QStringLiteral("panelHint"));
        starHint->setWordWrap(true);
        s->layout->addWidget(starHint);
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
    struct SpaceSnapshot {
        maplite::ViewMode mode = maplite::ViewMode::Mode2D;
        bool starField = false;
        bool starInteractive = false;
        double pitch = 0.0;
    };
    auto spaceSnapshot = std::make_shared<SpaceSnapshot>();
    auto spaceCaptured = std::make_shared<bool>(false);
    addDemoButton(s, QStringLiteral("3D-SPACE"), QStringLiteral("进入 3D 星空与星系交互"),
                  QStringLiteral("切换到 3D 地球模式并开启星空/星系悬停与点击反馈"),
                  [this, spaceSnapshot, spaceCaptured]() {
                      if (!*spaceCaptured) {
                          spaceSnapshot->mode = mapWidget_->viewMode();
                          spaceSnapshot->starField = mapWidget_->starFieldEnabled();
                          spaceSnapshot->starInteractive = mapWidget_->starFieldInteractive();
                          spaceSnapshot->pitch = mapWidget_->pitchDeg();
                          *spaceCaptured = true;
                      }
                      mapWidget_->setViewMode(ViewMode::Mode3D);
                      if (starFieldCheck_) {
                          starFieldCheck_->setChecked(true);
                      }
                      if (starInteractiveCheck_) {
                          starInteractiveCheck_->setChecked(true);
                      }
                      mapWidget_->setPitchDeg(25.0);
                      setStatus(QStringLiteral(
                          "3D-SPACE: 已进入 3D 地球星空模式；悬停/点击星系将显示名称与信息；退出演示恢复"));
                  },
                  QStringLiteral("点击切换到 3D 地球模式、开启星空背景与星系交互并将俯仰角设为 25°；"
                                 "在 3D 模式下悬停/点击星系查看名称与信息，按住左键拖动旋转地球，退出演示恢复原视图状态。"),
                  [this, spaceSnapshot, spaceCaptured]() {
                      if (!*spaceCaptured) {
                          return;
                      }
                      *spaceCaptured = false;
                      mapWidget_->setStarFieldEnabled(spaceSnapshot->starField);
                      mapWidget_->setStarFieldInteractive(spaceSnapshot->starInteractive);
                      if (starFieldCheck_) {
                          const QSignalBlocker blocker(starFieldCheck_);
                          starFieldCheck_->setChecked(spaceSnapshot->starField);
                      }
                      if (starInteractiveCheck_) {
                          const QSignalBlocker blocker(starInteractiveCheck_);
                          starInteractiveCheck_->setChecked(spaceSnapshot->starInteractive);
                      }
                      mapWidget_->setViewMode(spaceSnapshot->mode);
                      mapWidget_->setPitchDeg(spaceSnapshot->pitch);
                      mapWidget_->update();
                  });
}
