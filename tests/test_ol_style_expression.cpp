#include "maplite/core/Map.h"
#include "maplite/feature/Feature.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/source/VectorSource.h"
#include "maplite/style/StyleExpression.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>
#include <cmath>

using namespace maplite;
using namespace maplite::style;

namespace {
Feature makeFeature(const QVariantMap& props, GeometryType type = GeometryType::Point)
{
    Feature f;
    f.setId(QStringLiteral("f"));
    if (type == GeometryType::Point) {
        f.setGeometry(std::make_shared<geom::Point>(Coordinate(0, 0)));
    } else {
        f.setGeometry(std::make_shared<geom::LineString>(
            QVector<Coordinate>{Coordinate(0, 0), Coordinate(1, 1)}));
    }
    f.setProperties(props);
    return f;
}

QJsonValue j(const char* literal)
{
    return QJsonValue(QJsonDocument::fromJson(QByteArray(literal)).toVariant().toString());
}

QJsonValue parse(const char* json)
{
    return QJsonDocument::fromJson(QByteArray(json)).array();
}
} // namespace

class TestOlStyleExpression : public QObject {
    Q_OBJECT
private slots:
    void expressionsEvaluateOperators();
    void styleJsonBuildsStyleFromExpressions();
    void filterIntegrationInLayerAndHitTest();
};

void TestOlStyleExpression::expressionsEvaluateOperators()
{
    const Feature f = makeFeature({{QStringLiteral("name"), QStringLiteral("Road")},
                                   {QStringLiteral("lanes"), 4},
                                   {QStringLiteral("color"), QStringLiteral("#ff0000")}});
    QString error;
    QCOMPARE(StyleExpression::evaluate(parse(R"(["get","name"])"), f, 1.0, 5.0, &error).toString(),
             QStringLiteral("Road"));
    QVERIFY(StyleExpression::evaluate(parse(R"(["==",["get","lanes"],4])"), f, 1.0, 5.0).toBool());
    QVERIFY(StyleExpression::evaluate(parse(R"(["all",[">",["get","lanes"],2],["!=",["get","name"],"River"]])"), f, 1.0, 5.0).toBool());
    QVERIFY(!StyleExpression::evaluate(parse(R"(["any",[">",["get","lanes"],10],["<",["zoom"],3]])"), f, 1.0, 5.0).toBool());
    QCOMPARE(StyleExpression::evaluate(parse(R"(["*",["+",["get","lanes"],2],3])"), f, 1.0, 5.0).toDouble(), 18.0);
    QCOMPARE(StyleExpression::evaluate(parse(R"(["concat",["get","name"],"-",["to-string",["get","lanes"]]])"), f, 1.0, 5.0).toString(), QStringLiteral("Road-4"));
    QCOMPARE(StyleExpression::evaluate(parse(R"(["geometry-type"])"), f, 1.0, 5.0).toString(), QStringLiteral("Point"));
    QCOMPARE(StyleExpression::evaluate(parse(R"(["zoom"])"), f, 1.0, 7.5).toDouble(), 7.5);
    QCOMPARE(StyleExpression::evaluate(parse(R"(["case",["==",["get","lanes"],4],"big","small"])"), f, 1.0, 5.0).toString(), QStringLiteral("big"));
    QCOMPARE(StyleExpression::evaluate(parse(R"(["step",["zoom"],10,5,20,8,30])"), f, 1.0, 6.0).toDouble(), 20.0);
    QCOMPARE(StyleExpression::evaluate(parse(R"(["step",["zoom"],10,5,20,8,30])"), f, 1.0, 2.0).toDouble(), 10.0);
    QCOMPARE(StyleExpression::evaluate(parse(R"(["step",["zoom"],10,5,20,8,30])"), f, 1.0, 25.0).toDouble(), 30.0);
    QCOMPARE(StyleExpression::evaluate(parse(R"(["interpolate",["linear"],["zoom"],0,10,10,20])"), f, 1.0, 5.0).toDouble(), 15.0);
    QCOMPARE(StyleExpression::evaluate(parse(R"(["has","name"])"), f, 1.0, 5.0).toBool(), true);
    QCOMPARE(StyleExpression::evaluate(parse(R"(["coalesce",["get","missing"],"fallback"])"), f, 1.0, 5.0).toString(), QStringLiteral("fallback"));
    const QColor c = StyleExpression::evaluate(parse(R"(["to-color",["get","color"]])"), f, 1.0, 5.0).value<QColor>();
    QCOMPARE(c, QColor(QStringLiteral("#ff0000")));

    QString err;
    StyleExpression::evaluate(parse(R"(["unknown-op",1])"), f, 1.0, 5.0, &err);
    QVERIFY(!err.isEmpty());
    QVERIFY(!StyleExpression::isValid(parse(R"(["nope"])"), &err));
}

void TestOlStyleExpression::styleJsonBuildsStyleFromExpressions()
{
    const Feature f = makeFeature({{QStringLiteral("name"), QStringLiteral("Main St")},
                                   {QStringLiteral("color"), QStringLiteral("#00ff00")},
                                   {QStringLiteral("w"), 2.0},
                                   {QStringLiteral("r"), 5.0}});
    QJsonParseError pe;
    const QJsonObject obj = QJsonDocument::fromJson(R"({
      "stroke":{"color":["get","color"],"width":["*",["get","w"],2.0],"dash":[6,3]},
      "circle":{"radius":["+",3,["get","r"]],"color":["get","color"]},
      "text":{"property":"name","fontSize":["interpolate",["linear"],["zoom"],0,10,10,20],"color":"#112233"}
    })", &pe).object();
    QCOMPARE(pe.error, QJsonParseError::NoError);
    QString error;
    const Style s = StyleExpression::styleFromJson(obj, f, 1.0, 5.0, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(s.stroke.has_value());
    QCOMPARE(s.stroke->color, QColor(QStringLiteral("#00ff00")));
    QVERIFY(std::abs(s.stroke->width - 4.0f) < 1e-6);
    QCOMPARE(s.stroke->lineDash.size(), 2);
    QVERIFY(s.circle.has_value());
    QVERIFY(std::abs(s.circle->radius - 8.0f) < 1e-6);
    QCOMPARE(s.circle->fill.color, QColor(QStringLiteral("#00ff00")));
    QVERIFY(s.text.has_value());
    QCOMPARE(s.text->text, QStringLiteral("Main St"));
    QVERIFY(std::abs(s.text->fontSize - 15.0f) < 1e-4);
    QCOMPARE(s.text->color, QColor(QStringLiteral("#112233")));

    const StyleFunction fn = StyleExpression::makeStyleFunction(obj);
    Feature f2 = makeFeature({{QStringLiteral("name"), QStringLiteral("Other")},
                              {QStringLiteral("color"), QStringLiteral("#0000ff")},
                              {QStringLiteral("w"), 1.0},
                              {QStringLiteral("r"), 1.0}});
    const Style s2 = fn(f2, 1.0);
    QCOMPARE(s2.stroke->color, QColor(QStringLiteral("#0000ff")));
    QVERIFY(std::abs(s2.circle->radius - 4.0f) < 1e-6);
}

void TestOlStyleExpression::filterIntegrationInLayerAndHitTest()
{
    Map map;
    map.setViewportSize(400, 300);
    map.view()->setCenter(Coordinate(0.0, 0.0));
    map.view()->setZoom(2.0);

    source::VectorSource src;
    auto a = std::make_shared<Feature>(QStringLiteral("a"),
                                       std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    a->properties().insert(QStringLiteral("kind"), QStringLiteral("keep"));
    auto b = std::make_shared<Feature>(QStringLiteral("b"),
                                       std::make_shared<geom::Point>(Coordinate(0.0, 0.0)));
    b->properties().insert(QStringLiteral("kind"), QStringLiteral("drop"));
    src.addFeatures({a, b});

    auto layer = std::make_shared<layer::VectorLayer>();
    layer->setId(QStringLiteral("v"));
    layer->setSource(&src);
    Style st;
    st.circle = CircleStyle{6.0f, Fill{QColor(255, 0, 0, 255)}, Stroke{}};
    layer->setStyle(st);
    QVERIFY(layer->acceptsFeature(*a, 1.0));
    QVERIFY(layer->acceptsFeature(*b, 1.0));
    layer->setFilter(StyleExpression::makeFilter(parse(R"(["==",["get","kind"],"keep"])")));
    QVERIFY(layer->acceptsFeature(*a, 1.0));
    QVERIFY(!layer->acceptsFeature(*b, 1.0));
    map.addLayer(layer);

    const QPointF center = map.getPixelFromCoordinate(Coordinate(0.0, 0.0));
    const auto hits = map.getFeaturesAtPixel(center, 6.0);
    QCOMPARE(hits.size(), 1);
    QCOMPARE(hits.first()->id(), QStringLiteral("a"));

    // Invalid filter expression fails closed (empty filter = reject all).
    const auto bad = StyleExpression::makeFilter(parse(R"(["bogus"])"));
    QVERIFY(!bad);
}

QTEST_MAIN(TestOlStyleExpression)
#include "test_ol_style_expression.moc"
