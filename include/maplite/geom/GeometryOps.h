#pragma once

#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"

#include <QString>
#include <QVector>
#include <memory>

namespace maplite {
namespace geom {
namespace ops {

/** 平面缓冲：点->圆多边形，线->两侧偏移带，面->外环扩张（洞收缩）；负距离/退化输入返回 nullptr。 */
std::shared_ptr<Geometry> buffer(const Geometry& geometry, double distance, int segmentsPerCircle = 32);

/** Chaikin 曲线平滑（保留闭合环起终点语义）。 */
QVector<Coordinate> chaikinSmooth(const QVector<Coordinate>& coords, int iterations = 1,
                                  bool closed = false);
std::shared_ptr<Geometry> chaikinSmooth(const Geometry& geometry, int iterations = 1);

/** 按长度比例 f∈[0,1] 在折线上插值取点。 */
bool interpolate(const QVector<Coordinate>& line, double fraction, Coordinate* out);
/** 沿折线等距采点（spacing<=0 返回空；includeLast 时包含终点）。 */
QVector<Coordinate> equallySpacedPoints(const QVector<Coordinate>& line, double spacing,
                                        bool includeLast = true);
/** 按参数区间 [t0,t1] 截取子线（参数按顶点累计长度归一化）。 */
QVector<Coordinate> sliceAlong(const QVector<Coordinate>& line, double t0, double t1);
/** 按属性/位置条件过滤线段（回调返回 true 保留该段）；返回保留段组成的 MultiLineString。 */
QVector<QVector<Coordinate>> filterSegments(const QVector<Coordinate>& line,
                                            const std::function<bool(int index, const Coordinate& a,
                                                                     const Coordinate& b)>& keep);

/** 将多条线/多个点合成一个 MultiLineString / MultiPoint 要素。 */
std::shared_ptr<Feature> mergeLinesAsFeature(const QVector<QVector<Coordinate>>& lines,
                                             const QString& id = QString());
std::shared_ptr<Feature> mergePointsAsFeature(const QVector<Coordinate>& points,
                                              const QString& id = QString());

/** 经纬网格要素生成：经线/纬线，属性 kind=lon/lat 与 value（度）。 */
QVector<std::shared_ptr<Feature>> graticule(double minLon, double minLat, double maxLon,
                                            double maxLat, double stepDeg,
                                            const QString& toProjection = QStringLiteral("EPSG:4326"));

} // namespace ops
} // namespace geom
} // namespace maplite
