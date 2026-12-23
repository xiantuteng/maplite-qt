#include "maplite/core/Projection.h"
#include "maplite/format/VectorFormats.h"
#include "maplite/geom/GeometryOps.h"

#include <QDataStream>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::format;
using namespace maplite::geom;
using namespace maplite::geom::ops;

namespace {
QByteArray bigEndianPoint(double x, double y)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::BigEndian);
    out << quint8(0) << quint32(1) << x << y;
    return bytes;
}
} // namespace

class TestOlVectorFormatsAndOps : public QObject {
    Q_OBJECT
private slots:
    void kmlGpxIgc();
    void osmTopoJsonWkb();
    void bufferOperations();
    void smoothingInterpolationAndGraticule();
};

void TestOlVectorFormatsAndOps::kmlGpxIgc()
{
    const QByteArray kml = R"(<?xml version="1.0"?>
<kml xmlns="http://www.opengis.net/kml/2.2"><Document>
<Placemark id="p1"><name>A</name><description>desc</description><Point><coordinates>116.4,39.9,50</coordinates></Point></Placemark>
<Placemark><name>B</name><LineString><coordinates>0,0 1,1</coordinates></LineString></Placemark>
<Placemark><name>C</name><Polygon><outerBoundaryIs><LinearRing><coordinates>0,0 4,0 4,4 0,4 0,0</coordinates></LinearRing></outerBoundaryIs></Polygon></Placemark>
</Document></kml>)";
    VectorReadOptions opt;
    opt.featureProjection.clear();
    KmlFormat kmlFmt;
    const auto kfeatures = kmlFmt.readFeatures(kml, opt);
    QCOMPARE(kfeatures.size(), 3);
    QCOMPARE(kfeatures.at(0)->id(), QStringLiteral("p1"));
    QCOMPARE(kfeatures.at(0)->property(QStringLiteral("name")).toString(), QStringLiteral("A"));
    QCOMPARE(kfeatures.at(0)->geometry()->type(), GeometryType::Point);
    const auto* kp = dynamic_cast<const Point*>(kfeatures.at(0)->geometry().get());
    QVERIFY(kp && kp->coordinate().hasZ);
    QVERIFY(std::abs(kp->coordinate().z - 50.0) < 1e-9);
    QCOMPARE(kfeatures.at(1)->geometry()->type(), GeometryType::LineString);
    QCOMPARE(kfeatures.at(2)->geometry()->type(), GeometryType::Polygon);
    QVERIFY(KmlFormat().readFeatures("<kml><broken>", opt).isEmpty());

    const QByteArray gpx = R"(<?xml version="1.0"?>
<gpx version="1.1" creator="test">
<wpt lat="39.9" lon="116.4"><ele>50.5</ele><name>W1</name></wpt>
<trk><name>T1</name><trkseg>
<trkpt lat="39.9" lon="116.4"><ele>50</ele></trkpt>
<trkpt lat="40.0" lon="116.5"><ele>60</ele></trkpt>
</trkseg></trk>
<rte><name>R1</name>
<rtept lat="30" lon="120"/><rtept lat="31" lon="121"/>
</rte>
</gpx>)";
    GpxFormat gpxFmt;
    const auto gfeatures = gpxFmt.readFeatures(gpx, opt);
    QVERIFY(gfeatures.size() >= 2);
    QCOMPARE(gfeatures.at(0)->geometry()->type(), GeometryType::Point);
    QVERIFY(gfeatures.at(0)->property(QStringLiteral("name")).toString() == QStringLiteral("W1"));
    bool sawTrack = false;
    for (const auto& f : gfeatures) {
        if (f->property(QStringLiteral("name")).toString() == QStringLiteral("T1")
            && f->geometry()->type() == GeometryType::LineString) {
            const auto* l = dynamic_cast<const LineString*>(f->geometry().get());
            QCOMPARE(l->coordinates().size(), 2);
            QVERIFY(std::abs(l->coordinates().first().x - 116.4) < 1e-9);
            sawTrack = true;
        }
    }
    QVERIFY(sawTrack);

    const QByteArray igc =
        "HFPLTPILOT:Test Pilot\r\n"
        "HFDTE230626\r\n"
        "B1200004630000N00700000EA0150001505\r\n"
        "B1201004631000N00701000EA0155001555\r\n";
    IgcFormat igcFmt;
    const auto ifeatures = igcFmt.readFeatures(igc, opt);
    QCOMPARE(ifeatures.size(), 1);
    QCOMPARE(ifeatures.at(0)->property(QStringLiteral("pilot")).toString(),
             QStringLiteral("Test Pilot"));
    const auto* itrack = dynamic_cast<const LineString*>(ifeatures.at(0)->geometry().get());
    QVERIFY(itrack && itrack->coordinates().size() == 2);
    QVERIFY(std::abs(itrack->coordinates().first().x - 7.0) < 1e-3);
    QVERIFY(std::abs(itrack->coordinates().first().y - 46.5) < 1e-3);
    QVERIFY(std::abs(itrack->coordinates().first().z - 1500.0) < 1e-6);
    QVERIFY(IgcFormat().readFeatures("nothing", opt).isEmpty());
}

void TestOlVectorFormatsAndOps::osmTopoJsonWkb()
{
    VectorReadOptions opt;
    opt.featureProjection.clear();
    const QByteArray osm = R"(<?xml version="1.0"?>
<osm version="0.6">
<node id="1" lat="0" lon="0"><tag k="name" v="N1"/></node>
<node id="2" lat="0" lon="1"/>
<node id="3" lat="1" lon="1"/>
<node id="4" lat="1" lon="0"/>
<node id="5" lat="0" lon="0"/>
<way id="10"><nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="4"/><nd ref="5"/><tag k="building" v="yes"/></way>
</osm>)";
    const auto ofeatures = OsmXmlFormat().readFeatures(osm, opt);
    QVERIFY(ofeatures.size() >= 2);
    bool sawPolygon = false;
    for (const auto& f : ofeatures) {
        if (f->id() == QStringLiteral("way/10")) {
            QCOMPARE(f->geometry()->type(), GeometryType::Polygon);
            QVERIFY(f->property(QStringLiteral("building")).toString() == QStringLiteral("yes"));
            sawPolygon = true;
        }
    }
    QVERIFY(sawPolygon);

    const QByteArray topo = R"({
      "type":"Topology",
      "transform":{"scale":[1,1],"translate":[0,0]},
      "arcs":[[[0,0],[10,0],[0,10]],[[20,0],[5,0]]],
      "objects":{
        "line":{"type":"LineString","arcs":[0],"properties":{"name":"L"}},
        "rev":{"type":"LineString","arcs":[-1],"properties":{"name":"R"}},
        "pt":{"type":"Point","coordinates":[3,4],"properties":{"id":7}}
      }
    })";
    const auto tfeatures = TopoJsonFormat().readFeatures(topo, opt);
    QCOMPARE(tfeatures.size(), 3);
    bool sawLine = false, sawRev = false, sawPoint = false;
    for (const auto& f : tfeatures) {
        if (f->property(QStringLiteral("name")).toString() == QStringLiteral("L")) {
            const auto* l = dynamic_cast<const LineString*>(f->geometry().get());
            QVERIFY(l && l->coordinates().size() == 3);
            QVERIFY(l->coordinates().at(1).approximatelyEqual(Coordinate(10, 0), 1e-9));
            sawLine = true;
        } else if (f->property(QStringLiteral("name")).toString() == QStringLiteral("R")) {
            const auto* l = dynamic_cast<const LineString*>(f->geometry().get());
            QVERIFY(l && l->coordinates().size() == 3);
            QVERIFY(std::abs(l->coordinates().first().x - 10.0) < 1e-9);
            QVERIFY(std::abs(l->coordinates().first().y - 10.0) < 1e-9);
            QVERIFY(l->coordinates().last().approximatelyEqual(Coordinate(0, 0), 1e-9));
            sawRev = true;
        } else if (f->property(QStringLiteral("id")).toInt() == 7) {
            const auto* p = dynamic_cast<const Point*>(f->geometry().get());
            QVERIFY(p && p->coordinate().approximatelyEqual(Coordinate(3, 4), 1e-9));
            sawPoint = true;
        }
    }
    QVERIFY(sawLine && sawRev && sawPoint);

    // WKB roundtrip for all supported geometry types.
    WkbFormat wkb;
    QVector<std::shared_ptr<Geometry>> geoms;
    geoms << std::make_shared<Point>(Coordinate(1, 2, 3))
          << std::make_shared<LineString>(QVector<Coordinate>{Coordinate(0, 0), Coordinate(3, 4)})
          << std::make_shared<Polygon>(QVector<QVector<Coordinate>>{
                 {Coordinate(0, 0), Coordinate(4, 0), Coordinate(4, 4), Coordinate(0, 4), Coordinate(0, 0)},
                 {Coordinate(1, 1), Coordinate(1, 2), Coordinate(2, 2), Coordinate(2, 1), Coordinate(1, 1)}})
          << std::make_shared<MultiPoint>(QVector<Coordinate>{Coordinate(1, 1), Coordinate(2, 2)})
          << std::make_shared<MultiLineString>(QVector<QVector<Coordinate>>{
                 {Coordinate(0, 0), Coordinate(1, 1)}, {Coordinate(2, 2), Coordinate(3, 3)}})
          << std::make_shared<MultiPolygon>(QVector<QVector<QVector<Coordinate>>>{
                 {{Coordinate(0, 0), Coordinate(2, 0), Coordinate(2, 2), Coordinate(0, 0)}}})
          << std::make_shared<GeometryCollection>(QVector<std::shared_ptr<Geometry>>{
                 std::make_shared<Point>(Coordinate(9, 9)),
                 std::make_shared<LineString>(QVector<Coordinate>{Coordinate(0, 0), Coordinate(1, 0)})});
    for (const auto& g : geoms) {
        const QByteArray bytes = wkb.writeGeometry(*g);
        QVERIFY(!bytes.isEmpty());
        const auto features = wkb.readFeatures(bytes, opt);
        QCOMPARE(features.size(), 1);
        QCOMPARE(features.first()->geometry()->type(), g->type());
    }
    const auto pointBack = wkb.readFeatures(wkb.writeGeometry(*geoms.first()), opt);
    const auto* pb = dynamic_cast<const Point*>(pointBack.first()->geometry().get());
    QVERIFY(pb && std::abs(pb->coordinate().x - 1) < 1e-12 && std::abs(pb->coordinate().y - 2) < 1e-12);

    const auto bigPoint = wkb.readFeatures(bigEndianPoint(12.5, -7.25), opt);
    QCOMPARE(bigPoint.size(), 1);
    const auto* bp = dynamic_cast<const Point*>(bigPoint.first()->geometry().get());
    QVERIFY(bp && bp->coordinate().approximatelyEqual(Coordinate(12.5, -7.25), 1e-12));
    QVERIFY(wkb.readFeatures(QByteArray::fromHex("01ffffffff"), opt).isEmpty());
    QVERIFY(wkb.writeGeometry(Circle(Coordinate(0, 0), 5)).isEmpty());
}

void TestOlVectorFormatsAndOps::bufferOperations()
{
    auto contains = [](const std::shared_ptr<Geometry>& g, const Coordinate& c) {
        const auto* p = dynamic_cast<const Polygon*>(g.get());
        return p && p->contains(c);
    };
    auto pb = buffer(Point(Coordinate(0, 0)), 10.0, 16);
    QVERIFY(pb && pb->type() == GeometryType::Polygon);
    const Extent pe = pb->extent();
    QVERIFY(std::abs(pe.minX + 10.0) < 1e-6 && std::abs(pe.maxX - 10.0) < 1e-6);
    QVERIFY(contains(pb, Coordinate(9, 0)));

    auto lb = buffer(LineString(QVector<Coordinate>{Coordinate(0, 0), Coordinate(10, 0)}), 2.0, 12);
    QVERIFY(lb && lb->type() == GeometryType::Polygon);
    QVERIFY(contains(lb, Coordinate(5, 1.5)));
    QVERIFY(!contains(lb, Coordinate(5, 3.0)));
    QVERIFY(!contains(lb, Coordinate(-1, 0)));
    QVERIFY(contains(lb, Coordinate(0.2, 0)));

    auto poly = Polygon(QVector<QVector<Coordinate>>{{
        Coordinate(0, 0), Coordinate(10, 0), Coordinate(10, 10), Coordinate(0, 10), Coordinate(0, 0)}});
    auto polyB = buffer(poly, 1.0, 12);
    QVERIFY(polyB && polyB->type() == GeometryType::Polygon);
    const Extent pbExt = polyB->extent();
    QVERIFY(std::abs(pbExt.minX + 1.0) < 1e-6);
    QVERIFY(std::abs(pbExt.maxX - 11.0) < 1e-6);
    QVERIFY(std::abs(pbExt.minY + 1.0) < 1e-6);
    QVERIFY(std::abs(pbExt.maxY - 11.0) < 1e-6);
    QVERIFY(contains(polyB, Coordinate(5, 5)));
    QVERIFY(contains(polyB, Coordinate(-0.5, 5)));
    QVERIFY(!contains(polyB, Coordinate(-1.5, 5)));

    QVERIFY(buffer(Point(Coordinate(0, 0)), 0.0) == nullptr);
    QVERIFY(buffer(Point(Coordinate(0, 0)), -1.0) == nullptr);
    QVERIFY(buffer(Circle(Coordinate(0, 0), 2), 1.0) == nullptr);
}

void TestOlVectorFormatsAndOps::smoothingInterpolationAndGraticule()
{
    const QVector<Coordinate> line = {Coordinate(0, 0), Coordinate(10, 0), Coordinate(10, 10)};
    const auto smooth = chaikinSmooth(line, 1, false);
    QCOMPARE(smooth.size(), 6); // first + 2*2 + last
    QVERIFY(smooth.first().approximatelyEqual(line.first(), 1e-9));
    QVERIFY(smooth.last().approximatelyEqual(line.last(), 1e-9));
    QVERIFY(smooth.at(1).approximatelyEqual(Coordinate(2.5, 0), 1e-9));

    const QVector<Coordinate> square = {Coordinate(0, 0), Coordinate(10, 0),
                                        Coordinate(10, 10), Coordinate(0, 10), Coordinate(0, 0)};
    auto smoothPoly = chaikinSmooth(Polygon(QVector<QVector<Coordinate>>{square}), 2);
    QCOMPARE(smoothPoly->type(), GeometryType::Polygon);

    Coordinate mid;
    QVERIFY(interpolate(line, 0.25, &mid));
    QVERIFY(mid.approximatelyEqual(Coordinate(5, 0), 1e-9));
    QVERIFY(interpolate(line, 0.5, &mid));
    QVERIFY(mid.approximatelyEqual(Coordinate(10, 0), 1e-9));
    QVERIFY(interpolate(line, 1.0, &mid));
    QVERIFY(mid.approximatelyEqual(Coordinate(10, 10), 1e-9));
    QVERIFY(!interpolate({}, 0.5, &mid));

    const auto spaced = equallySpacedPoints(line, 5.0, true);
    QCOMPARE(spaced.size(), 5);
    QVERIFY(spaced.at(1).approximatelyEqual(Coordinate(5, 0), 1e-9));
    QVERIFY(spaced.at(2).approximatelyEqual(Coordinate(10, 0), 1e-9));
    QVERIFY(spaced.at(3).approximatelyEqual(Coordinate(10, 5), 1e-9));
    QVERIFY(spaced.last().approximatelyEqual(Coordinate(10, 10), 1e-9));
    const auto noLast = equallySpacedPoints(line, 5.0, false);
    QCOMPARE(noLast.size(), 4);

    const auto sub = sliceAlong(line, 0.25, 0.75);
    QVERIFY(sub.size() >= 3);
    QVERIFY(sub.first().approximatelyEqual(Coordinate(5, 0), 1e-9));
    QVERIFY(sub.last().approximatelyEqual(Coordinate(10, 5), 1e-9));

    const auto filtered = filterSegments(line, [](int i, const Coordinate&, const Coordinate&) {
        return i == 1;
    });
    QCOMPARE(filtered.size(), 1);
    QVERIFY(filtered.first().first().approximatelyEqual(Coordinate(10, 0), 1e-9));

    auto mergedPoints = mergePointsAsFeature({Coordinate(1, 2), Coordinate(3, 4)}, QStringLiteral("pts"));
    QCOMPARE(mergedPoints->id(), QStringLiteral("pts"));
    QCOMPARE(mergedPoints->geometry()->type(), GeometryType::MultiPoint);
    auto mergedLines = mergeLinesAsFeature({{Coordinate(0, 0), Coordinate(1, 1)}});
    QCOMPARE(mergedLines->geometry()->type(), GeometryType::MultiLineString);

    const auto grid = graticule(-10, -10, 10, 10, 10.0);
    QCOMPARE(grid.size(), 6);
    int lonLines = 0, latLines = 0;
    for (const auto& f : grid) {
        const QString kind = f->property(QStringLiteral("kind")).toString();
        if (kind == QStringLiteral("lon")) ++lonLines;
        if (kind == QStringLiteral("lat")) ++latLines;
        QCOMPARE(f->geometry()->type(), GeometryType::LineString);
        QVERIFY(f->geometry()->extent().isValid());
    }
    QCOMPARE(lonLines, 3);
    QCOMPARE(latLines, 3);
    const auto gridMerc = graticule(-10, -10, 10, 10, 10.0, QStringLiteral("EPSG:3857"));
    QCOMPARE(gridMerc.size(), 6);
    QVERIFY(std::abs(gridMerc.first()->geometry()->extent().maxX) > 1000.0);
}

QTEST_MAIN(TestOlVectorFormatsAndOps)
#include "test_ol_vector_formats_and_ops.moc"
