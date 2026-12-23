#include "maplite/format/VectorFormats.h"

#include "maplite/core/Projection.h"
#include "maplite/geom/Geometry.h"

#include <QBuffer>
#include <QDataStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QStringList>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>

namespace maplite {
namespace format {
namespace {

void applyProjection(const std::shared_ptr<Feature>& feature, const VectorReadOptions& options)
{
    if (!feature || !feature->geometry() || options.dataProjection.isEmpty()
        || options.featureProjection.isEmpty()
        || options.dataProjection.compare(options.featureProjection, Qt::CaseInsensitive) == 0) {
        return;
    }
    feature->geometry()->transform(options.dataProjection, options.featureProjection);
}

QVector<std::shared_ptr<Feature>> applyProjectionAll(QVector<std::shared_ptr<Feature>> features,
                                                     const VectorReadOptions& options)
{
    for (const auto& f : features) {
        applyProjection(f, options);
    }
    return features;
}

QVector<Coordinate> parseCoordinateList(const QString& text)
{
    QVector<Coordinate> out;
    const QStringList tuples = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString& tuple : tuples) {
        const QStringList parts = tuple.split(QLatin1Char(','), Qt::KeepEmptyParts);
        if (parts.size() < 2) {
            continue;
        }
        bool okX = false, okY = false;
        const double x = parts.at(0).toDouble(&okX);
        const double y = parts.at(1).toDouble(&okY);
        if (!okX || !okY || !std::isfinite(x) || !std::isfinite(y)) {
            continue;
        }
        Coordinate c(x, y);
        if (parts.size() >= 3) {
            bool okZ = false;
            const double z = parts.at(2).toDouble(&okZ);
            if (okZ && std::isfinite(z)) {
                c.z = z;
                c.hasZ = true;
            }
        }
        out.append(c);
    }
    return out;
}

std::shared_ptr<geom::Geometry> parseKmlGeometry(QXmlStreamReader& xml);

std::vector<std::shared_ptr<geom::Geometry>> parseKmlMulti(QXmlStreamReader& xml)
{
    std::vector<std::shared_ptr<geom::Geometry>> geoms;
    while (xml.readNextStartElement()) {
        auto g = parseKmlGeometry(xml);
        if (g) {
            geoms.push_back(g);
        }
    }
    return geoms;
}

std::shared_ptr<geom::Geometry> parseKmlGeometry(QXmlStreamReader& xml)
{
    const QString tag = xml.name().toString();
    auto readCoords = [&]() {
        QVector<Coordinate> coords;
        while (xml.readNextStartElement()) {
            if (xml.name() == QLatin1String("coordinates")) {
                coords = parseCoordinateList(xml.readElementText());
            } else {
                xml.skipCurrentElement();
            }
        }
        return coords;
    };
    if (tag == QLatin1String("Point")) {
        const auto c = readCoords();
        if (c.isEmpty()) {
            return nullptr;
        }
        return std::make_shared<geom::Point>(c.first());
    }
    if (tag == QLatin1String("LineString") || tag == QLatin1String("LinearRing")) {
        const auto c = readCoords();
        if (c.isEmpty()) {
            return nullptr;
        }
        return std::make_shared<geom::LineString>(c);
    }
    if (tag == QLatin1String("Polygon")) {
        QVector<QVector<Coordinate>> rings;
        while (xml.readNextStartElement()) {
            if (xml.name() == QLatin1String("outerBoundaryIs")
                || xml.name() == QLatin1String("innerBoundaryIs")) {
                const bool outer = xml.name() == QLatin1String("outerBoundaryIs");
                QVector<Coordinate> ring;
                while (xml.readNextStartElement()) {
                    if (xml.name() == QLatin1String("LinearRing")) {
                        auto g = parseKmlGeometry(xml);
                        if (auto* ls = dynamic_cast<geom::LineString*>(g.get())) {
                            ring = ls->coordinates();
                        }
                    } else {
                        xml.skipCurrentElement();
                    }
                }
                if (!ring.isEmpty()) {
                    if (outer) {
                        rings.prepend(ring);
                    } else {
                        rings.append(ring);
                    }
                }
            } else {
                xml.skipCurrentElement();
            }
        }
        if (rings.isEmpty()) {
            return nullptr;
        }
        return std::make_shared<geom::Polygon>(rings);
    }
    if (tag == QLatin1String("MultiGeometry")) {
        const auto geoms = parseKmlMulti(xml);
        if (geoms.empty()) {
            return nullptr;
        }
        QVector<std::shared_ptr<geom::Geometry>> out;
        for (const auto& g : geoms) {
            out.append(g);
        }
        return std::make_shared<geom::GeometryCollection>(out);
    }
    xml.skipCurrentElement();
    return nullptr;
}

void transformGeomForWrite(const geom::Geometry& g, const VectorReadOptions& options)
{
    Q_UNUSED(g);
    Q_UNUSED(options);
}

// -- WKB helpers -----------------------------------------------------------

struct WkbReader {
    const QByteArray& data;
    int pos = 0;
    bool ok = true;

    bool hasBytes(int n) const { return ok && n >= 0 && pos + n <= data.size(); }
    quint8 u8()
    {
        if (!hasBytes(1)) {
            ok = false;
            return 0;
        }
        return static_cast<quint8>(data.at(pos++));
    }
    quint32 u32(bool little)
    {
        if (!hasBytes(4)) {
            ok = false;
            return 0;
        }
        const auto* p = reinterpret_cast<const uchar*>(data.constData() + pos);
        pos += 4;
        if (little) {
            return static_cast<quint32>(p[0]) | (static_cast<quint32>(p[1]) << 8)
                | (static_cast<quint32>(p[2]) << 16) | (static_cast<quint32>(p[3]) << 24);
        }
        return (static_cast<quint32>(p[0]) << 24) | (static_cast<quint32>(p[1]) << 16)
            | (static_cast<quint32>(p[2]) << 8) | static_cast<quint32>(p[3]);
    }
    double f64(bool little)
    {
        const quint64 lo = u32(little);
        const quint64 hi = u32(little);
        quint64 bits = little ? (lo | (hi << 32)) : ((lo << 32) | hi);
        double d = 0.0;
        std::memcpy(&d, &bits, sizeof(d));
        return d;
    }
    Coordinate point(bool little, bool hasZ)
    {
        Coordinate c;
        c.x = f64(little);
        c.y = f64(little);
        if (hasZ) {
            c.z = f64(little);
            c.hasZ = true;
        }
        return c;
    }
};

std::shared_ptr<geom::Geometry> readWkbGeom(WkbReader& r, int depth = 0)
{
    if (!r.ok || depth > 16) {
        return nullptr;
    }
    const quint8 order = r.u8();
    if (order != 0 && order != 1) {
        r.ok = false;
        return nullptr;
    }
    const bool little = (order == 1);
    quint32 type = r.u32(little);
    bool hasZ = false;
    bool hasM = false;
    if (type & 0x80000000u) {
        hasZ = true;
        type &= ~0x80000000u;
    }
    if (type & 0x40000000u) {
        hasM = true;
        type &= ~0x40000000u;
    }
    if (type >= 1000) {
        const quint32 base = (type - 1) % 1000 + 1;
        const quint32 dim = (type - 1) / 1000;
        hasZ = hasZ || dim == 1 || dim == 3;
        hasM = hasM || dim == 2 || dim == 3;
        type = base;
    }
    const bool skipM = hasM;
    auto readPoint = [&]() {
        Coordinate c = r.point(little, hasZ);
        if (skipM) {
            r.f64(little);
        }
        return c;
    };
    auto readPointArray = [&]() {
        QVector<Coordinate> pts;
        const quint32 n = r.u32(little);
        if (n > 10000000u) {
            r.ok = false;
            return pts;
        }
        pts.reserve(static_cast<int>(n));
        for (quint32 i = 0; i < n && r.ok; ++i) {
            pts.append(readPoint());
        }
        return pts;
    };
    switch (type) {
    case 1:
        return std::make_shared<geom::Point>(readPoint());
    case 2:
        return std::make_shared<geom::LineString>(readPointArray());
    case 3: {
        const quint32 nRings = r.u32(little);
        QVector<QVector<Coordinate>> rings;
        for (quint32 i = 0; i < nRings && r.ok; ++i) {
            rings.append(readPointArray());
        }
        return std::make_shared<geom::Polygon>(rings);
    }
    case 4: {
        const quint32 n = r.u32(little);
        QVector<Coordinate> pts;
        for (quint32 i = 0; i < n && r.ok; ++i) {
            if (auto g = readWkbGeom(r, depth + 1)) {
                if (auto* p = dynamic_cast<geom::Point*>(g.get())) {
                    pts.append(p->coordinate());
                }
            }
        }
        return std::make_shared<geom::MultiPoint>(pts);
    }
    case 5: {
        const quint32 n = r.u32(little);
        QVector<QVector<Coordinate>> lines;
        for (quint32 i = 0; i < n && r.ok; ++i) {
            if (auto g = readWkbGeom(r, depth + 1)) {
                if (auto* ls = dynamic_cast<geom::LineString*>(g.get())) {
                    lines.append(ls->coordinates());
                }
            }
        }
        return std::make_shared<geom::MultiLineString>(lines);
    }
    case 6: {
        const quint32 n = r.u32(little);
        QVector<QVector<QVector<Coordinate>>> polys;
        for (quint32 i = 0; i < n && r.ok; ++i) {
            if (auto g = readWkbGeom(r, depth + 1)) {
                if (auto* p = dynamic_cast<geom::Polygon*>(g.get())) {
                    polys.append(p->rings());
                }
            }
        }
        return std::make_shared<geom::MultiPolygon>(polys);
    }
    case 7: {
        const quint32 n = r.u32(little);
        QVector<std::shared_ptr<geom::Geometry>> geoms;
        for (quint32 i = 0; i < n && r.ok; ++i) {
            if (auto g = readWkbGeom(r, depth + 1)) {
                geoms.append(g);
            }
        }
        return std::make_shared<geom::GeometryCollection>(geoms);
    }
    default:
        r.ok = false;
        return nullptr;
    }
}

void writeU32(QDataStream& out, quint32 v) { out << v; }
void writePoint(QDataStream& out, const Coordinate& c)
{
    out << static_cast<double>(c.x);
    out << static_cast<double>(c.y);
}
void writeWkb(QDataStream& out, const geom::Geometry& g)
{
    out << static_cast<quint8>(1); // little endian
    switch (g.type()) {
    case GeometryType::Point: {
        const auto& p = static_cast<const geom::Point&>(g);
        writeU32(out, 1);
        writePoint(out, p.coordinate());
        break;
    }
    case GeometryType::LineString: {
        const auto& l = static_cast<const geom::LineString&>(g);
        writeU32(out, 2);
        writeU32(out, static_cast<quint32>(l.coordinates().size()));
        for (const Coordinate& c : l.coordinates()) writePoint(out, c);
        break;
    }
    case GeometryType::Polygon: {
        const auto& p = static_cast<const geom::Polygon&>(g);
        writeU32(out, 3);
        writeU32(out, static_cast<quint32>(p.rings().size()));
        for (const auto& ring : p.rings()) {
            writeU32(out, static_cast<quint32>(ring.size()));
            for (const Coordinate& c : ring) writePoint(out, c);
        }
        break;
    }
    case GeometryType::MultiPoint: {
        const auto& mp = static_cast<const geom::MultiPoint&>(g);
        writeU32(out, 4);
        writeU32(out, static_cast<quint32>(mp.coordinates().size()));
        for (const Coordinate& c : mp.coordinates()) {
            out << static_cast<quint8>(1);
            writeU32(out, 1);
            writePoint(out, c);
        }
        break;
    }
    case GeometryType::MultiLineString: {
        const auto& ml = static_cast<const geom::MultiLineString&>(g);
        writeU32(out, 5);
        writeU32(out, static_cast<quint32>(ml.lines().size()));
        for (const auto& line : ml.lines()) {
            out << static_cast<quint8>(1);
            writeU32(out, 2);
            writeU32(out, static_cast<quint32>(line.size()));
            for (const Coordinate& c : line) writePoint(out, c);
        }
        break;
    }
    case GeometryType::MultiPolygon: {
        const auto& mp = static_cast<const geom::MultiPolygon&>(g);
        writeU32(out, 6);
        writeU32(out, static_cast<quint32>(mp.polygons().size()));
        for (const auto& poly : mp.polygons()) {
            out << static_cast<quint8>(1);
            writeU32(out, 3);
            writeU32(out, static_cast<quint32>(poly.size()));
            for (const auto& ring : poly) {
                writeU32(out, static_cast<quint32>(ring.size()));
                for (const Coordinate& c : ring) writePoint(out, c);
            }
        }
        break;
    }
    case GeometryType::GeometryCollection: {
        const auto& gc = static_cast<const geom::GeometryCollection&>(g);
        writeU32(out, 7);
        writeU32(out, static_cast<quint32>(gc.geometries().size()));
        for (const auto& child : gc.geometries()) {
            if (child) writeWkb(out, *child);
        }
        break;
    }
    default:
        break;
    }
}

} // namespace

QVector<std::shared_ptr<Feature>> KmlFormat::readFeatures(const QByteArray& xml,
                                                          const VectorReadOptions& options) const
{
    QVector<std::shared_ptr<Feature>> out;
    QXmlStreamReader reader(xml);
    int counter = 0;
    while (!reader.atEnd()) {
        reader.readNext();
        if (!reader.isStartElement() || reader.name() != QLatin1String("Placemark")) {
            continue;
        }
        auto feature = std::make_shared<Feature>();
        feature->setId(QStringLiteral("kml-%1").arg(++counter));
        if (reader.attributes().hasAttribute(QStringLiteral("id"))) {
            feature->setId(reader.attributes().value(QStringLiteral("id")).toString());
        }
        QVector<std::shared_ptr<geom::Geometry>> geoms;
        while (reader.readNextStartElement()) {
            const QString tag = reader.name().toString();
            if (tag == QLatin1String("name")) {
                feature->properties().insert(QStringLiteral("name"), reader.readElementText());
            } else if (tag == QLatin1String("description")) {
                feature->properties().insert(QStringLiteral("description"),
                                             reader.readElementText());
            } else if (tag == QLatin1String("Point") || tag == QLatin1String("LineString")
                       || tag == QLatin1String("Polygon") || tag == QLatin1String("MultiGeometry")
                       || tag == QLatin1String("LinearRing")) {
                if (auto g = parseKmlGeometry(reader)) {
                    geoms.append(g);
                }
            } else {
                reader.skipCurrentElement();
            }
        }
        if (geoms.isEmpty()) {
            continue;
        }
        if (geoms.size() == 1) {
            feature->setGeometry(geoms.first());
        } else {
            feature->setGeometry(std::make_shared<geom::GeometryCollection>(geoms));
        }
        out.append(feature);
    }
    if (reader.hasError() && out.isEmpty()) {
        return {};
    }
    return applyProjectionAll(out, options);
}

QVector<std::shared_ptr<Feature>> GpxFormat::readFeatures(const QByteArray& xml,
                                                          const VectorReadOptions& options) const
{
    QVector<std::shared_ptr<Feature>> out;
    QXmlStreamReader reader(xml);
    int counter = 0;
    auto readAttribPoint = [&]() {
        Coordinate c;
        c.x = reader.attributes().value(QStringLiteral("lon")).toDouble();
        c.y = reader.attributes().value(QStringLiteral("lat")).toDouble();
        return c;
    };
    while (!reader.atEnd()) {
        reader.readNext();
        if (!reader.isStartElement()) {
            continue;
        }
        const QString tag = reader.name().toString();
        if (tag == QLatin1String("wpt")) {
            auto feature = std::make_shared<Feature>();
            feature->setId(QStringLiteral("gpx-%1").arg(++counter));
            Coordinate c = readAttribPoint();
            while (reader.readNextStartElement()) {
                const QString child = reader.name().toString();
                if (child == QLatin1String("ele")) {
                    bool ok = false;
                    const double z = reader.readElementText().toDouble(&ok);
                    if (ok) {
                        c.z = z;
                        c.hasZ = true;
                    }
                } else if (child == QLatin1String("name") || child == QLatin1String("desc")
                           || child == QLatin1String("time") || child == QLatin1String("sym")) {
                    feature->properties().insert(child, reader.readElementText());
                } else {
                    reader.skipCurrentElement();
                }
            }
            feature->setGeometry(std::make_shared<geom::Point>(c));
            out.append(feature);
        } else if (tag == QLatin1String("trk") || tag == QLatin1String("rte")) {
            auto feature = std::make_shared<Feature>();
            feature->setId(QStringLiteral("gpx-%1").arg(++counter));
            QVector<QVector<Coordinate>> lines;
            auto readPoints = [&](const QString& pointTag) {
                QVector<Coordinate> line;
                while (reader.readNextStartElement()) {
                    if (reader.name() == pointTag) {
                        Coordinate c = readAttribPoint();
                        while (reader.readNextStartElement()) {
                            if (reader.name() == QLatin1String("ele")) {
                                bool ok = false;
                                const double z = reader.readElementText().toDouble(&ok);
                                if (ok) {
                                    c.z = z;
                                    c.hasZ = true;
                                }
                            } else {
                                reader.skipCurrentElement();
                            }
                        }
                        line.append(c);
                    } else if (reader.name() == QLatin1String("name")
                               || reader.name() == QLatin1String("desc")
                               || reader.name() == QLatin1String("type")) {
                        feature->properties().insert(reader.name().toString(),
                                                     reader.readElementText());
                    } else {
                        reader.skipCurrentElement();
                    }
                }
                if (line.size() >= 2) {
                    lines.append(line);
                }
            };
            if (tag == QLatin1String("rte")) {
                while (reader.readNextStartElement()) {
                    if (reader.name() == QLatin1String("rtept")) {
                        // Re-enter the generic point reader manually.
                        Coordinate c = readAttribPoint();
                        QVector<Coordinate> line;
                        line.append(c);
                        while (reader.readNextStartElement()) {
                            if (reader.name() == QLatin1String("ele")) {
                                bool ok = false;
                                const double z = reader.readElementText().toDouble(&ok);
                                if (ok) {
                                    line.last().z = z;
                                    line.last().hasZ = true;
                                }
                            } else {
                                reader.skipCurrentElement();
                            }
                        }
                        // Continue collecting subsequent rtept siblings.
                        while (reader.readNextStartElement()) {
                            if (reader.name() == QLatin1String("rtept")) {
                                Coordinate c2 = readAttribPoint();
                                while (reader.readNextStartElement()) {
                                    if (reader.name() == QLatin1String("ele")) {
                                        bool ok = false;
                                        const double z =
                                            reader.readElementText().toDouble(&ok);
                                        if (ok) {
                                            c2.z = z;
                                            c2.hasZ = true;
                                        }
                                    } else {
                                        reader.skipCurrentElement();
                                    }
                                }
                                line.append(c2);
                            } else if (reader.name() == QLatin1String("name")
                                       || reader.name() == QLatin1String("desc")) {
                                feature->properties().insert(reader.name().toString(),
                                                             reader.readElementText());
                            } else {
                                reader.skipCurrentElement();
                            }
                        }
                        if (line.size() >= 2) {
                            lines.append(line);
                        }
                        break;
                    } else if (reader.name() == QLatin1String("name")
                               || reader.name() == QLatin1String("desc")) {
                        feature->properties().insert(reader.name().toString(),
                                                     reader.readElementText());
                    } else {
                        reader.skipCurrentElement();
                    }
                }
            } else {
                while (reader.readNextStartElement()) {
                    if (reader.name() == QLatin1String("trkseg")) {
                        QVector<Coordinate> line;
                        while (reader.readNextStartElement()) {
                            if (reader.name() == QLatin1String("trkpt")) {
                                Coordinate c = readAttribPoint();
                                while (reader.readNextStartElement()) {
                                    if (reader.name() == QLatin1String("ele")) {
                                        bool ok = false;
                                        const double z =
                                            reader.readElementText().toDouble(&ok);
                                        if (ok) {
                                            c.z = z;
                                            c.hasZ = true;
                                        }
                                    } else {
                                        reader.skipCurrentElement();
                                    }
                                }
                                line.append(c);
                            } else {
                                reader.skipCurrentElement();
                            }
                        }
                        if (line.size() >= 2) {
                            lines.append(line);
                        }
                    } else if (reader.name() == QLatin1String("name")
                               || reader.name() == QLatin1String("desc")
                               || reader.name() == QLatin1String("type")) {
                        feature->properties().insert(reader.name().toString(),
                                                     reader.readElementText());
                    } else {
                        reader.skipCurrentElement();
                    }
                }
            }
            Q_UNUSED(readPoints);
            if (lines.size() == 1) {
                feature->setGeometry(std::make_shared<geom::LineString>(lines.first()));
            } else if (lines.size() > 1) {
                feature->setGeometry(std::make_shared<geom::MultiLineString>(lines));
            } else {
                continue;
            }
            out.append(feature);
        }
    }
    return applyProjectionAll(out, options);
}

QVector<std::shared_ptr<Feature>> IgcFormat::readFeatures(const QByteArray& igc,
                                                          const VectorReadOptions& options) const
{
    QVector<Coordinate> track;
    QString pilot;
    QString glider;
    QString date;
    const QString text = QString::fromLatin1(igc);
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                         Qt::SkipEmptyParts);
    auto parseCoord = [](const QString& degMin, bool isLat, bool* ok) -> double {
        *ok = false;
        const int degDigits = isLat ? 2 : 3;
        if (degMin.size() < degDigits + 5) {
            return 0.0;
        }
        bool okDeg = false, okMin = false, okFrac = false;
        const double deg = degMin.left(degDigits).toDouble(&okDeg);
        const double minInt = degMin.mid(degDigits, 2).toDouble(&okMin);
        const double minFrac = degMin.mid(degDigits + 2, 3).toDouble(&okFrac);
        if (!okDeg || !okMin || !okFrac) {
            return 0.0;
        }
        *ok = true;
        return deg + (minInt + minFrac / 1000.0) / 60.0;
    };
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.startsWith(QLatin1String("HFPLTPILOT"))) {
            pilot = line.mid(11).trimmed();
        } else if (line.startsWith(QLatin1String("HFGTYGLIDERTYPE"))) {
            glider = line.mid(15).trimmed();
        } else if (line.startsWith(QLatin1String("HFDTE"))) {
            date = line.mid(5, 6);
        } else if (line.startsWith(QLatin1String("B")) && line.size() >= 35) {
            bool okLat = false, okLon = false;
            double lat = parseCoord(line.mid(7, 7), true, &okLat);
            double lon = parseCoord(line.mid(15, 8), false, &okLon);
            if (!okLat || !okLon) {
                continue;
            }
            if (line.at(14) == QLatin1Char('S')) lat = -lat;
            if (line.at(23) == QLatin1Char('W')) lon = -lon;
            bool okAlt = false;
            const double alt = line.mid(25, 5).toDouble(&okAlt);
            Coordinate c(lon, lat);
            if (okAlt) {
                c.z = alt;
                c.hasZ = true;
            }
            track.append(c);
        }
    }
    QVector<std::shared_ptr<Feature>> out;
    if (track.size() < 2) {
        return out;
    }
    auto feature = std::make_shared<Feature>();
    feature->setId(QStringLiteral("igc-track"));
    feature->setGeometry(std::make_shared<geom::LineString>(track));
    if (!pilot.isEmpty()) feature->properties().insert(QStringLiteral("pilot"), pilot);
    if (!glider.isEmpty()) feature->properties().insert(QStringLiteral("glider"), glider);
    if (!date.isEmpty()) feature->properties().insert(QStringLiteral("date"), date);
    out.append(feature);
    return applyProjectionAll(out, options);
}

QVector<std::shared_ptr<Feature>> OsmXmlFormat::readFeatures(const QByteArray& xml,
                                                             const VectorReadOptions& options) const
{
    QVector<std::shared_ptr<Feature>> out;
    QXmlStreamReader reader(xml);
    QHash<QString, Coordinate> nodes;
    QVector<std::shared_ptr<Feature>> nodeFeatures;
    QVector<std::shared_ptr<Feature>> wayFeatures;
    while (!reader.atEnd()) {
        reader.readNext();
        if (!reader.isStartElement()) {
            continue;
        }
        const QString tag = reader.name().toString();
        if (tag == QLatin1String("node")) {
            const QString id = reader.attributes().value(QStringLiteral("id")).toString();
            bool okLat = false, okLon = false;
            const double lat = reader.attributes().value(QStringLiteral("lat")).toDouble(&okLat);
            const double lon = reader.attributes().value(QStringLiteral("lon")).toDouble(&okLon);
            if (!okLat || !okLon) {
                reader.skipCurrentElement();
                continue;
            }
            const Coordinate c(lon, lat);
            if (!id.isEmpty()) {
                nodes.insert(id, c);
            }
            auto feature = std::make_shared<Feature>();
            feature->setId(QStringLiteral("node/%1").arg(id));
            feature->setGeometry(std::make_shared<geom::Point>(c));
            if (!id.isEmpty()) feature->properties().insert(QStringLiteral("_osm_id"), id);
            bool hasTags = false;
            while (reader.readNextStartElement()) {
                if (reader.name() == QLatin1String("tag")) {
                    const QString k = reader.attributes().value(QStringLiteral("k")).toString();
                    const QString v = reader.attributes().value(QStringLiteral("v")).toString();
                    if (!k.isEmpty()) {
                        feature->properties().insert(k, v);
                        hasTags = true;
                    }
                    reader.skipCurrentElement();
                } else {
                    reader.skipCurrentElement();
                }
            }
            if (hasTags) {
                nodeFeatures.append(feature);
            }
        } else if (tag == QLatin1String("way")) {
            auto feature = std::make_shared<Feature>();
            const QString id = reader.attributes().value(QStringLiteral("id")).toString();
            feature->setId(QStringLiteral("way/%1").arg(id));
            if (!id.isEmpty()) feature->properties().insert(QStringLiteral("_osm_id"), id);
            QStringList refs;
            QStringList tagKeys;
            while (reader.readNextStartElement()) {
                if (reader.name() == QLatin1String("nd")) {
                    refs.append(reader.attributes().value(QStringLiteral("ref")).toString());
                    reader.skipCurrentElement();
                } else if (reader.name() == QLatin1String("tag")) {
                    const QString k = reader.attributes().value(QStringLiteral("k")).toString();
                    const QString v = reader.attributes().value(QStringLiteral("v")).toString();
                    if (!k.isEmpty()) {
                        feature->properties().insert(k, v);
                        tagKeys.append(k);
                    }
                    reader.skipCurrentElement();
                } else {
                    reader.skipCurrentElement();
                }
            }
            QVector<Coordinate> coords;
            for (const QString& ref : refs) {
                if (nodes.contains(ref)) {
                    coords.append(nodes.value(ref));
                }
            }
            if (coords.size() < 2) {
                continue;
            }
            const bool closed = coords.size() >= 4
                && coords.first().approximatelyEqual(coords.last(), 1e-9);
            const bool area = closed
                && (!feature->property(QStringLiteral("area")).toString().isEmpty()
                    || feature->property(QStringLiteral("building")).toString() == QLatin1String("yes")
                    || tagKeys.contains(QStringLiteral("building"))
                    || tagKeys.contains(QStringLiteral("landuse")));
            if (area) {
                feature->setGeometry(std::make_shared<geom::Polygon>(
                    QVector<QVector<Coordinate>>{coords}));
            } else if (closed && feature->property(QStringLiteral("natural")).toString()
                                   == QLatin1String("coastline")) {
                feature->setGeometry(std::make_shared<geom::LineString>(coords));
            } else {
                feature->setGeometry(std::make_shared<geom::LineString>(coords));
            }
            wayFeatures.append(feature);
        }
    }
    out = nodeFeatures;
    out += wayFeatures;
    return applyProjectionAll(out, options);
}

QVector<std::shared_ptr<Feature>> TopoJsonFormat::readFeatures(const QByteArray& json,
                                                               const VectorReadOptions& options) const
{
    QVector<std::shared_ptr<Feature>> out;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        return out;
    }
    const QJsonObject root = doc.object();
    double scaleX = 1.0, scaleY = 1.0, translateX = 0.0, translateY = 0.0;
    if (root.value(QStringLiteral("transform")).isObject()) {
        const QJsonObject tr = root.value(QStringLiteral("transform")).toObject();
        const QJsonArray sc = tr.value(QStringLiteral("scale")).toArray();
        const QJsonArray tl = tr.value(QStringLiteral("translate")).toArray();
        if (sc.size() == 2) {
            scaleX = sc.at(0).toDouble(1.0);
            scaleY = sc.at(1).toDouble(1.0);
        }
        if (tl.size() == 2) {
            translateX = tl.at(0).toDouble(0.0);
            translateY = tl.at(1).toDouble(0.0);
        }
    }
    QVector<QVector<Coordinate>> arcs;
    const QJsonArray arcsArr = root.value(QStringLiteral("arcs")).toArray();
    arcs.reserve(arcsArr.size());
    for (const QJsonValue& av : arcsArr) {
        const QJsonArray points = av.toArray();
        QVector<Coordinate> line;
        double px = 0.0, py = 0.0;
        for (const QJsonValue& pv : points) {
            const QJsonArray pa = pv.toArray();
            if (pa.size() < 2) {
                continue;
            }
            const double dx = pa.at(0).toDouble();
            const double dy = pa.at(1).toDouble();
            px += dx;
            py += dy;
            line.append(Coordinate(px * scaleX + translateX, py * scaleY + translateY));
        }
        arcs.append(line);
    }
    auto decodeArc = [&](int index, bool reverse) {
        QVector<Coordinate> line;
        if (index < 0) {
            reverse = !reverse;
            index = ~index;
        }
        if (index < 0 || index >= arcs.size()) {
            return line;
        }
        line = arcs.at(index);
        if (reverse) {
            std::reverse(line.begin(), line.end());
        }
        return line;
    };
    auto decodeArcList = [&](const QJsonArray& indices) {
        QVector<Coordinate> line;
        for (const QJsonValue& iv : indices) {
            const QVector<Coordinate> arc = decodeArc(iv.toInt(), false);
            for (int i = 0; i < arc.size(); ++i) {
                if (i == 0 && !line.isEmpty() && line.last().approximatelyEqual(arc.first(), 1e-9)) {
                    continue;
                }
                line.append(arc.at(i));
            }
        }
        return line;
    };
    std::function<std::shared_ptr<geom::Geometry>(const QJsonObject&)> parseGeom =
        [&](const QJsonObject& obj) -> std::shared_ptr<geom::Geometry> {
        const QString type = obj.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("Point")) {
            const QJsonArray c = obj.value(QStringLiteral("coordinates")).toArray();
            if (c.size() < 2) {
                return nullptr;
            }
            return std::make_shared<geom::Point>(
                Coordinate(c.at(0).toDouble() * scaleX + translateX,
                           c.at(1).toDouble() * scaleY + translateY));
        }
        if (type == QLatin1String("MultiPoint")) {
            QVector<Coordinate> pts;
            for (const QJsonValue& cv : obj.value(QStringLiteral("coordinates")).toArray()) {
                const QJsonArray c = cv.toArray();
                if (c.size() >= 2) {
                    pts.append(Coordinate(c.at(0).toDouble() * scaleX + translateX,
                                          c.at(1).toDouble() * scaleY + translateY));
                }
            }
            return std::make_shared<geom::MultiPoint>(pts);
        }
        if (type == QLatin1String("LineString")) {
            return std::make_shared<geom::LineString>(
                decodeArcList(obj.value(QStringLiteral("arcs")).toArray()));
        }
        if (type == QLatin1String("MultiLineString")) {
            QVector<QVector<Coordinate>> lines;
            for (const QJsonValue& lv : obj.value(QStringLiteral("arcs")).toArray()) {
                lines.append(decodeArcList(lv.toArray()));
            }
            return std::make_shared<geom::MultiLineString>(lines);
        }
        if (type == QLatin1String("Polygon")) {
            QVector<QVector<Coordinate>> rings;
            for (const QJsonValue& rv : obj.value(QStringLiteral("arcs")).toArray()) {
                rings.append(decodeArcList(rv.toArray()));
            }
            return std::make_shared<geom::Polygon>(rings);
        }
        if (type == QLatin1String("MultiPolygon")) {
            QVector<QVector<QVector<Coordinate>>> polys;
            for (const QJsonValue& pv : obj.value(QStringLiteral("arcs")).toArray()) {
                QVector<QVector<Coordinate>> rings;
                for (const QJsonValue& rv : pv.toArray()) {
                    rings.append(decodeArcList(rv.toArray()));
                }
                polys.append(rings);
            }
            return std::make_shared<geom::MultiPolygon>(polys);
        }
        if (type == QLatin1String("GeometryCollection")) {
            QVector<std::shared_ptr<geom::Geometry>> geoms;
            for (const QJsonValue& gv : obj.value(QStringLiteral("geometries")).toArray()) {
                if (auto g = parseGeom(gv.toObject())) {
                    geoms.append(g);
                }
            }
            return std::make_shared<geom::GeometryCollection>(geoms);
        }
        return nullptr;
    };
    int counter = 0;
    std::function<void(const QJsonObject&)> parseObject = [&](const QJsonObject& obj) {
        const QString type = obj.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("GeometryCollection")) {
            for (const QJsonValue& gv : obj.value(QStringLiteral("geometries")).toArray()) {
                parseObject(gv.toObject());
            }
            return;
        }
        auto g = parseGeom(obj);
        if (!g) {
            return;
        }
        auto feature = std::make_shared<Feature>();
        const QString id = obj.contains(QStringLiteral("id"))
            ? obj.value(QStringLiteral("id")).toVariant().toString()
            : QStringLiteral("topo-%1").arg(++counter);
        feature->setId(id);
        feature->setGeometry(g);
        const QJsonObject props = obj.value(QStringLiteral("properties")).toObject();
        for (auto it = props.constBegin(); it != props.constEnd(); ++it) {
            feature->properties().insert(it.key(), it.value().toVariant());
        }
        out.append(feature);
    };
    const QJsonObject objects = root.value(QStringLiteral("objects")).toObject();
    for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
        parseObject(it.value().toObject());
    }
    return applyProjectionAll(out, options);
}

QVector<std::shared_ptr<Feature>> WkbFormat::readFeatures(const QByteArray& wkb,
                                                          const VectorReadOptions& options) const
{
    QVector<std::shared_ptr<Feature>> out;
    if (wkb.isEmpty()) {
        return out;
    }
    int offset = 0;
    int counter = 0;
    while (offset < wkb.size()) {
        WkbReader reader{wkb, offset, true};
        auto g = readWkbGeom(reader);
        if (!reader.ok || !g) {
            break;
        }
        offset = reader.pos;
        auto feature = std::make_shared<Feature>();
        feature->setId(QStringLiteral("wkb-%1").arg(++counter));
        feature->setGeometry(g);
        out.append(feature);
    }
    return applyProjectionAll(out, options);
}

QByteArray WkbFormat::writeGeometry(const geom::Geometry& geometry) const
{
    if (geometry.type() == GeometryType::Circle) {
        return {};
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QDataStream out(&buffer);
    out.setByteOrder(QDataStream::LittleEndian);
    writeWkb(out, geometry);
    buffer.close();
    return bytes;
}

} // namespace format
} // namespace maplite
