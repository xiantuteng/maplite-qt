#include "maplite/format/WktFormat.h"
#include "maplite/core/Projection.h"

#include <QStringList>
#include <cmath>

namespace maplite {
namespace format {
namespace {

/**
 * WKT（Well-Known Text）递归下降解析器。
 * 支持 Point、LineString、Polygon（含孔洞）、Multi*、GeometryCollection 及可选 Z/M/ZM 维度；
 * 严格校验空白分隔符、声明维度与最大嵌套深度，非法输入统一返回 nullptr。
 */
class WktParser {
public:
    explicit WktParser(const QString& text) : text_(text) {}

    /** 解析完整 WKT 文本并确认末尾无多余非法字符。 */
    std::shared_ptr<geom::Geometry> parse()
    {
        skipWs();
        auto g = parseGeometry();
        skipWs();
        if (!g || pos_ != text_.size()) {
            return nullptr;
        }
        return g;
    }

private:
    /** GEOMETRYCOLLECTION 允许的最大嵌套深度，防止恶意深度输入导致栈溢出。 */
    static constexpr int kMaxNestingDepth = 32;

    /** 声明的坐标维度修饰符。 */
    enum class Dim {
        XY = 0, ///< 二维坐标 (x, y)
        Z,      ///< 三维坐标 (x, y, z)
        M,      ///< 带度量值坐标 (x, y, m)
        ZM      ///< 四维坐标 (x, y, z, m)
    };

    void skipWs()
    {
        while (pos_ < text_.size() && text_.at(pos_).isSpace()) {
            ++pos_;
        }
    }

    /** 坐标数字之间必须有空白，避免把 `1-2` 误解析为两个数。 */
    bool requireWs()
    {
        if (pos_ >= text_.size() || !text_.at(pos_).isSpace()) {
            return false;
        }
        skipWs();
        return true;
    }

    bool nextLooksLikeNumber()
    {
        const int save = pos_;
        skipWs();
        bool looks = false;
        if (pos_ < text_.size()) {
            const QChar c = text_.at(pos_);
            looks = c.isDigit() || c == QLatin1Char('+') || c == QLatin1Char('-')
                || c == QLatin1Char('.');
        }
        pos_ = save;
        return looks;
    }

    int requiredOrdinates() const
    {
        switch (dim_) {
        case Dim::Z:
        case Dim::M:
            return 3;
        case Dim::ZM:
            return 4;
        case Dim::XY:
        default:
            return 2;
        }
    }

    bool consume(QChar ch)
    {
        skipWs();
        if (pos_ < text_.size() && text_.at(pos_) == ch) {
            ++pos_;
            return true;
        }
        return false;
    }

    QString readIdent()
    {
        skipWs();
        const int start = pos_;
        while (pos_ < text_.size()) {
            const QChar c = text_.at(pos_);
            if (c.isLetter() || c.isDigit() || c == QLatin1Char('_')) {
                ++pos_;
            } else {
                break;
            }
        }
        return text_.mid(start, pos_ - start).toUpper();
    }

    bool parseNumber(double& out)
    {
        skipWs();
        if (pos_ >= text_.size()) {
            return false;
        }
        const int start = pos_;
        if (text_.at(pos_) == QLatin1Char('+') || text_.at(pos_) == QLatin1Char('-')) {
            ++pos_;
        }
        bool digits = false;
        while (pos_ < text_.size() && text_.at(pos_).isDigit()) {
            digits = true;
            ++pos_;
        }
        if (pos_ < text_.size() && text_.at(pos_) == QLatin1Char('.')) {
            ++pos_;
            while (pos_ < text_.size() && text_.at(pos_).isDigit()) {
                digits = true;
                ++pos_;
            }
        }
        if (!digits) {
            pos_ = start;
            return false;
        }
        if (pos_ < text_.size() && (text_.at(pos_) == QLatin1Char('e') || text_.at(pos_) == QLatin1Char('E'))) {
            const int expPos = pos_;
            ++pos_;
            if (pos_ < text_.size() && (text_.at(pos_) == QLatin1Char('+') || text_.at(pos_) == QLatin1Char('-'))) {
                ++pos_;
            }
            bool expDigits = false;
            while (pos_ < text_.size() && text_.at(pos_).isDigit()) {
                expDigits = true;
                ++pos_;
            }
            if (!expDigits) {
                pos_ = expPos;
            }
        }
        bool ok = false;
        out = text_.mid(start, pos_ - start).toDouble(&ok);
        return ok && std::isfinite(out);
    }

    bool parseCoordinate(Coordinate& c)
    {
        double x = 0.0;
        double y = 0.0;
        if (!parseNumber(x) || !requireWs() || !parseNumber(y)) {
            return false;
        }
        c = Coordinate(x, y);
        const int extra = requiredOrdinates() - 2;
        double z = 0.0;
        double m = 0.0;
        if (extra >= 1) {
            if (!requireWs() || !parseNumber(z)) {
                return false;
            }
        }
        if (extra >= 2) {
            if (!requireWs() || !parseNumber(m)) {
                return false;
            }
        }
        if (dim_ == Dim::Z || dim_ == Dim::ZM) {
            c.z = z;
            c.hasZ = true;
        }
        // 多余坐标（例如二维 POINT 带了第三个数）视为非法。
        if (nextLooksLikeNumber()) {
            return false;
        }
        return true;
    }

    bool parseCoordinateList(QVector<Coordinate>& out)
    {
        if (!consume(QLatin1Char('('))) {
            return false;
        }
        skipWs();
        if (consume(QLatin1Char(')'))) {
            return true;
        }
        while (true) {
            Coordinate c;
            if (!parseCoordinate(c)) {
                return false;
            }
            out.push_back(c);
            skipWs();
            if (consume(QLatin1Char(','))) {
                continue;
            }
            return consume(QLatin1Char(')'));
        }
    }

    bool parseMultiPointCoords(QVector<Coordinate>& out)
    {
        if (!consume(QLatin1Char('('))) {
            return false;
        }
        skipWs();
        if (consume(QLatin1Char(')'))) {
            return true;
        }
        const bool parenthesized = (pos_ < text_.size() && text_.at(pos_) == QLatin1Char('('));
        while (true) {
            Coordinate c;
            if (parenthesized) {
                if (!consume(QLatin1Char('(')) || !parseCoordinate(c) || !consume(QLatin1Char(')'))) {
                    return false;
                }
            } else if (!parseCoordinate(c)) {
                return false;
            }
            out.push_back(c);
            skipWs();
            if (consume(QLatin1Char(','))) {
                continue;
            }
            return consume(QLatin1Char(')'));
        }
    }

    bool parsePolygonRings(QVector<QVector<Coordinate>>& rings)
    {
        if (!consume(QLatin1Char('('))) {
            return false;
        }
        skipWs();
        if (consume(QLatin1Char(')'))) {
            return true;
        }
        while (true) {
            QVector<Coordinate> ring;
            if (!parseCoordinateList(ring)) {
                return false;
            }
            rings.push_back(ring);
            skipWs();
            if (consume(QLatin1Char(','))) {
                continue;
            }
            return consume(QLatin1Char(')'));
        }
    }

    std::shared_ptr<geom::Geometry> parseGeometry()
    {
        if (depth_ >= kMaxNestingDepth) {
            return nullptr;
        }
        ++depth_;
        struct DepthGuard {
            int& depth;
            ~DepthGuard() { --depth; }
        } depthGuard{depth_};

        const Dim savedDim = dim_;
        dim_ = Dim::XY;
        struct DimGuard {
            Dim& dim;
            Dim saved;
            ~DimGuard() { dim = saved; }
        } dimGuard{dim_, savedDim};

        const QString type = readIdent();
        if (type.isEmpty()) {
            return nullptr;
        }
        skipWs();
        if (pos_ < text_.size()) {
            const QString dim = readIdent();
            if (!dim.isEmpty() && dim != QLatin1String("EMPTY")
                && dim != QLatin1String("Z") && dim != QLatin1String("M")
                && dim != QLatin1String("ZM")) {
                return nullptr;
            }
            if (dim == QLatin1String("EMPTY")) {
                return emptyGeometry(type);
            }
            skipWs();
            if (dim == QLatin1String("Z") || dim == QLatin1String("M") || dim == QLatin1String("ZM")) {
                if (dim == QLatin1String("Z")) {
                    dim_ = Dim::Z;
                } else if (dim == QLatin1String("M")) {
                    dim_ = Dim::M;
                } else {
                    dim_ = Dim::ZM;
                }
                skipWs();
                const QString maybeEmpty = readIdent();
                if (maybeEmpty == QLatin1String("EMPTY")) {
                    return emptyGeometry(type);
                }
                // rewind ident if not EMPTY - readIdent already consumed; if not empty we have a problem
                if (!maybeEmpty.isEmpty()) {
                    return nullptr;
                }
            } else if (!dim.isEmpty()) {
                return nullptr;
            }
        }
        return parseTypedGeometry(type);
    }

    std::shared_ptr<geom::Geometry> emptyGeometry(const QString& type)
    {
        if (type == QLatin1String("POINT")) {
            return std::make_shared<geom::Point>(geom::Point::empty());
        }
        if (type == QLatin1String("LINESTRING")) {
            return std::make_shared<geom::LineString>();
        }
        if (type == QLatin1String("POLYGON")) {
            return std::make_shared<geom::Polygon>();
        }
        if (type == QLatin1String("MULTIPOINT")) {
            return std::make_shared<geom::MultiPoint>();
        }
        if (type == QLatin1String("MULTILINESTRING")) {
            return std::make_shared<geom::MultiLineString>();
        }
        if (type == QLatin1String("MULTIPOLYGON")) {
            return std::make_shared<geom::MultiPolygon>();
        }
        if (type == QLatin1String("GEOMETRYCOLLECTION")) {
            return std::make_shared<geom::GeometryCollection>();
        }
        return nullptr;
    }

    std::shared_ptr<geom::Geometry> parseTypedGeometry(const QString& type)
    {
        if (type == QLatin1String("POINT")) {
            if (!consume(QLatin1Char('('))) {
                return nullptr;
            }
            Coordinate c;
            if (!parseCoordinate(c) || !consume(QLatin1Char(')'))) {
                return nullptr;
            }
            return std::make_shared<geom::Point>(c);
        }
        if (type == QLatin1String("LINESTRING")) {
            QVector<Coordinate> coords;
            if (!parseCoordinateList(coords)) {
                return nullptr;
            }
            return std::make_shared<geom::LineString>(coords);
        }
        if (type == QLatin1String("POLYGON")) {
            QVector<QVector<Coordinate>> rings;
            if (!parsePolygonRings(rings)) {
                return nullptr;
            }
            auto poly = std::make_shared<geom::Polygon>(rings);
            poly->closeRings();
            return poly;
        }
        if (type == QLatin1String("MULTIPOINT")) {
            QVector<Coordinate> coords;
            if (!parseMultiPointCoords(coords)) {
                return nullptr;
            }
            return std::make_shared<geom::MultiPoint>(coords);
        }
        if (type == QLatin1String("MULTILINESTRING")) {
            if (!consume(QLatin1Char('('))) {
                return nullptr;
            }
            QVector<QVector<Coordinate>> lines;
            skipWs();
            if (!consume(QLatin1Char(')'))) {
                while (true) {
                    QVector<Coordinate> line;
                    if (!parseCoordinateList(line)) {
                        return nullptr;
                    }
                    lines.push_back(line);
                    skipWs();
                    if (consume(QLatin1Char(','))) {
                        continue;
                    }
                    if (!consume(QLatin1Char(')'))) {
                        return nullptr;
                    }
                    break;
                }
            }
            return std::make_shared<geom::MultiLineString>(lines);
        }
        if (type == QLatin1String("MULTIPOLYGON")) {
            if (!consume(QLatin1Char('('))) {
                return nullptr;
            }
            QVector<QVector<QVector<Coordinate>>> polys;
            skipWs();
            if (!consume(QLatin1Char(')'))) {
                while (true) {
                    QVector<QVector<Coordinate>> rings;
                    if (!parsePolygonRings(rings)) {
                        return nullptr;
                    }
                    geom::Polygon tmp(rings);
                    tmp.closeRings();
                    polys.push_back(tmp.rings());
                    skipWs();
                    if (consume(QLatin1Char(','))) {
                        continue;
                    }
                    if (!consume(QLatin1Char(')'))) {
                        return nullptr;
                    }
                    break;
                }
            }
            return std::make_shared<geom::MultiPolygon>(polys);
        }
        if (type == QLatin1String("GEOMETRYCOLLECTION")) {
            if (!consume(QLatin1Char('('))) {
                return nullptr;
            }
            QVector<std::shared_ptr<geom::Geometry>> geoms;
            skipWs();
            if (!consume(QLatin1Char(')'))) {
                while (true) {
                    auto g = parseGeometry();
                    if (!g) {
                        return nullptr;
                    }
                    geoms.push_back(g);
                    skipWs();
                    if (consume(QLatin1Char(','))) {
                        continue;
                    }
                    if (!consume(QLatin1Char(')'))) {
                        return nullptr;
                    }
                    break;
                }
            }
            return std::make_shared<geom::GeometryCollection>(geoms);
        }
        return nullptr;
    }

    QString text_;
    int pos_ = 0;
    int depth_ = 0;
    Dim dim_ = Dim::XY;
};

QString formatNumber(double v)
{
    return QString::number(v, 'g', 16);
}

QString formatCoord(const Coordinate& c, bool includeZ)
{
    QString s = formatNumber(c.x) + QLatin1Char(' ') + formatNumber(c.y);
    if (includeZ && c.hasZ) {
        s += QLatin1Char(' ');
        s += formatNumber(c.z);
    }
    return s;
}

QString formatCoordList(const QVector<Coordinate>& coords, bool includeZ)
{
    QStringList parts;
    parts.reserve(coords.size());
    for (const Coordinate& c : coords) {
        parts.push_back(formatCoord(c, includeZ));
    }
    return QLatin1Char('(') + parts.join(QStringLiteral(", ")) + QLatin1Char(')');
}

bool geometryHasZ(const geom::Geometry& g);

bool coordsHaveZ(const QVector<Coordinate>& coords)
{
    for (const Coordinate& c : coords) {
        if (c.hasZ) {
            return true;
        }
    }
    return false;
}

bool geometryHasZ(const geom::Geometry& g)
{
    switch (g.type()) {
    case GeometryType::Point:
        return static_cast<const geom::Point&>(g).coordinate().hasZ;
    case GeometryType::LineString:
        return coordsHaveZ(static_cast<const geom::LineString&>(g).coordinates());
    case GeometryType::Polygon: {
        for (const auto& ring : static_cast<const geom::Polygon&>(g).rings()) {
            if (coordsHaveZ(ring)) {
                return true;
            }
        }
        return false;
    }
    case GeometryType::MultiPoint:
        return coordsHaveZ(static_cast<const geom::MultiPoint&>(g).coordinates());
    case GeometryType::MultiLineString: {
        for (const auto& line : static_cast<const geom::MultiLineString&>(g).lines()) {
            if (coordsHaveZ(line)) {
                return true;
            }
        }
        return false;
    }
    case GeometryType::MultiPolygon: {
        for (const auto& poly : static_cast<const geom::MultiPolygon&>(g).polygons()) {
            for (const auto& ring : poly) {
                if (coordsHaveZ(ring)) {
                    return true;
                }
            }
        }
        return false;
    }
    case GeometryType::GeometryCollection: {
        for (const auto& child : static_cast<const geom::GeometryCollection&>(g).geometries()) {
            if (child && geometryHasZ(*child)) {
                return true;
            }
        }
        return false;
    }
    case GeometryType::Circle:
        return static_cast<const geom::Circle&>(g).center().hasZ;
    default:
        return false;
    }
}

QString typePrefix(const QString& name, bool hasZ, bool includeZ)
{
    if (includeZ && hasZ) {
        return name + QStringLiteral(" Z ");
    }
    return name + QLatin1Char(' ');
}

QString writeGeometryImpl(const geom::Geometry& g, bool includeZ);

QString writeGeometryImpl(const geom::Geometry& g, bool includeZ)
{
    const bool hasZ = geometryHasZ(g);
    switch (g.type()) {
    case GeometryType::Point: {
        const auto& p = static_cast<const geom::Point&>(g);
        if (p.isEmpty()) {
            return typePrefix(QStringLiteral("POINT"), hasZ, includeZ) + QStringLiteral("EMPTY");
        }
        return typePrefix(QStringLiteral("POINT"), hasZ, includeZ) + QLatin1Char('(')
            + formatCoord(p.coordinate(), includeZ) + QLatin1Char(')');
    }
    case GeometryType::LineString: {
        const auto& l = static_cast<const geom::LineString&>(g);
        if (l.isEmpty()) {
            return typePrefix(QStringLiteral("LINESTRING"), hasZ, includeZ) + QStringLiteral("EMPTY");
        }
        return typePrefix(QStringLiteral("LINESTRING"), hasZ, includeZ)
            + formatCoordList(l.coordinates(), includeZ);
    }
    case GeometryType::Polygon: {
        const auto& p = static_cast<const geom::Polygon&>(g);
        if (p.isEmpty()) {
            return typePrefix(QStringLiteral("POLYGON"), hasZ, includeZ) + QStringLiteral("EMPTY");
        }
        QStringList rings;
        for (const auto& ring : p.rings()) {
            rings.push_back(formatCoordList(ring, includeZ));
        }
        return typePrefix(QStringLiteral("POLYGON"), hasZ, includeZ) + QLatin1Char('(')
            + rings.join(QStringLiteral(", ")) + QLatin1Char(')');
    }
    case GeometryType::MultiPoint: {
        const auto& mp = static_cast<const geom::MultiPoint&>(g);
        if (mp.isEmpty()) {
            return typePrefix(QStringLiteral("MULTIPOINT"), hasZ, includeZ) + QStringLiteral("EMPTY");
        }
        QStringList pts;
        for (const Coordinate& c : mp.coordinates()) {
            pts.push_back(QLatin1Char('(') + formatCoord(c, includeZ) + QLatin1Char(')'));
        }
        return typePrefix(QStringLiteral("MULTIPOINT"), hasZ, includeZ) + QLatin1Char('(')
            + pts.join(QStringLiteral(", ")) + QLatin1Char(')');
    }
    case GeometryType::MultiLineString: {
        const auto& ml = static_cast<const geom::MultiLineString&>(g);
        if (ml.isEmpty()) {
            return typePrefix(QStringLiteral("MULTILINESTRING"), hasZ, includeZ) + QStringLiteral("EMPTY");
        }
        QStringList lines;
        for (const auto& line : ml.lines()) {
            lines.push_back(formatCoordList(line, includeZ));
        }
        return typePrefix(QStringLiteral("MULTILINESTRING"), hasZ, includeZ) + QLatin1Char('(')
            + lines.join(QStringLiteral(", ")) + QLatin1Char(')');
    }
    case GeometryType::MultiPolygon: {
        const auto& mp = static_cast<const geom::MultiPolygon&>(g);
        if (mp.isEmpty()) {
            return typePrefix(QStringLiteral("MULTIPOLYGON"), hasZ, includeZ) + QStringLiteral("EMPTY");
        }
        QStringList polys;
        for (const auto& rings : mp.polygons()) {
            QStringList ringStrs;
            for (const auto& ring : rings) {
                ringStrs.push_back(formatCoordList(ring, includeZ));
            }
            polys.push_back(QLatin1Char('(') + ringStrs.join(QStringLiteral(", ")) + QLatin1Char(')'));
        }
        return typePrefix(QStringLiteral("MULTIPOLYGON"), hasZ, includeZ) + QLatin1Char('(')
            + polys.join(QStringLiteral(", ")) + QLatin1Char(')');
    }
    case GeometryType::GeometryCollection: {
        const auto& gc = static_cast<const geom::GeometryCollection&>(g);
        if (gc.isEmpty()) {
            return QStringLiteral("GEOMETRYCOLLECTION EMPTY");
        }
        QStringList parts;
        for (const auto& child : gc.geometries()) {
            if (child) {
                parts.push_back(writeGeometryImpl(*child, includeZ));
            }
        }
        return QStringLiteral("GEOMETRYCOLLECTION (") + parts.join(QStringLiteral(", "))
            + QLatin1Char(')');
    }
    case GeometryType::Circle: {
        const auto& c = static_cast<const geom::Circle&>(g);
        return typePrefix(QStringLiteral("POINT"), c.center().hasZ, includeZ) + QLatin1Char('(')
            + formatCoord(c.center(), includeZ) + QLatin1Char(')');
    }
    default:
        return QString();
    }
}

void maybeTransform(geom::Geometry* g, const QString& from, const QString& to)
{
    if (!g || to.isEmpty() || from.compare(to, Qt::CaseInsensitive) == 0) {
        return;
    }
    g->transform(from, to);
}

} // namespace

std::shared_ptr<geom::Geometry> WktFormat::readGeometry(const QString& wkt,
                                                        const WktReadOptions& options) const
{
    if (wkt.trimmed().isEmpty()) {
        return nullptr;
    }
    WktParser parser(wkt);
    auto g = parser.parse();
    maybeTransform(g.get(), options.dataProjection, options.featureProjection);
    return g;
}

QString WktFormat::writeGeometry(const geom::Geometry& geometry, const WktWriteOptions& options) const
{
    std::unique_ptr<geom::Geometry> clone = geometry.clone();
    if (clone && !options.featureProjection.isEmpty()
        && options.featureProjection.compare(options.dataProjection, Qt::CaseInsensitive) != 0) {
        clone->transform(options.featureProjection, options.dataProjection);
    }
    return writeGeometryImpl(clone ? *clone : geometry, options.includeZ);
}

} // namespace format
} // namespace maplite
