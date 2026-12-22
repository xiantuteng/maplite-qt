#include "maplite/format/MvtFormat.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/geom/Geometry.h"

#include <QUuid>
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace maplite {
namespace format {
namespace {

// ---- zlib helpers ----------------------------------------------------------

QByteArray gzipDecompress(const QByteArray& data)
{
    if (data.size() < 2 || static_cast<quint8>(data[0]) != 0x1f
        || static_cast<quint8>(data[1]) != 0x8b) {
        return data;
    }

    z_stream strm;
    std::memset(&strm, 0, sizeof(strm));
    if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK) {
        return {};
    }

    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    strm.avail_in = static_cast<uInt>(data.size());

    QByteArray out;
    char buf[16384];
    int ret = Z_OK;
    do {
        strm.next_out = reinterpret_cast<Bytef*>(buf);
        strm.avail_out = sizeof(buf);
        ret = inflate(&strm, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&strm);
            return {};
        }
        out.append(buf, static_cast<int>(sizeof(buf) - strm.avail_out));
    } while (ret != Z_STREAM_END);

    inflateEnd(&strm);
    return out;
}

QByteArray gzipCompress(const QByteArray& data)
{
    z_stream strm;
    std::memset(&strm, 0, sizeof(strm));
    if (deflateInit2(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY)
        != Z_OK) {
        return {};
    }
    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    strm.avail_in = static_cast<uInt>(data.size());

    QByteArray out;
    char buf[16384];
    int ret;
    do {
        strm.next_out = reinterpret_cast<Bytef*>(buf);
        strm.avail_out = sizeof(buf);
        ret = deflate(&strm, Z_FINISH);
        out.append(buf, static_cast<int>(sizeof(buf) - strm.avail_out));
    } while (ret == Z_OK);
    deflateEnd(&strm);
    return (ret == Z_STREAM_END) ? out : QByteArray();
}

// ---- protobuf wire reader/writer ------------------------------------------

class ProtoReader {
public:
    explicit ProtoReader(const QByteArray& data)
        : data_(data)
    {
    }

    bool exhausted() const { return pos_ >= data_.size(); }

    bool readKey(int& field, int& wire)
    {
        quint64 key = 0;
        if (!readVarint(key)) {
            return false;
        }
        field = static_cast<int>(key >> 3);
        wire = static_cast<int>(key & 0x7);
        return true;
    }

    bool readVarint(quint64& out)
    {
        out = 0;
        int shift = 0;
        while (pos_ < data_.size() && shift < 64) {
            const quint8 b = static_cast<quint8>(data_.at(pos_++));
            out |= static_cast<quint64>(b & 0x7f) << shift;
            if ((b & 0x80) == 0) {
                return true;
            }
            shift += 7;
        }
        return false;
    }

    bool readBytes(QByteArray& out)
    {
        quint64 len = 0;
        if (!readVarint(len) || pos_ + static_cast<int>(len) > data_.size()) {
            return false;
        }
        out = data_.mid(pos_, static_cast<int>(len));
        pos_ += static_cast<int>(len);
        return true;
    }

    bool skip(int wire)
    {
        if (wire == 0) {
            quint64 v = 0;
            return readVarint(v);
        }
        if (wire == 1) {
            if (pos_ + 8 > data_.size()) {
                return false;
            }
            pos_ += 8;
            return true;
        }
        if (wire == 2) {
            QByteArray tmp;
            return readBytes(tmp);
        }
        if (wire == 5) {
            if (pos_ + 4 > data_.size()) {
                return false;
            }
            pos_ += 4;
            return true;
        }
        return false;
    }

    bool readFixed32(quint32& out)
    {
        if (pos_ + 4 > data_.size()) {
            return false;
        }
        std::memcpy(&out, data_.constData() + pos_, 4);
        pos_ += 4;
        return true;
    }

    bool readFixed64(quint64& out)
    {
        if (pos_ + 8 > data_.size()) {
            return false;
        }
        std::memcpy(&out, data_.constData() + pos_, 8);
        pos_ += 8;
        return true;
    }

private:
    QByteArray data_;
    int pos_ = 0;
};

class ProtoWriter {
public:
    void writeKey(int field, int wire)
    {
        writeVarint(static_cast<quint64>((field << 3) | wire));
    }

    void writeVarint(quint64 v)
    {
        while (v >= 0x80) {
            data_.append(static_cast<char>((v & 0x7f) | 0x80));
            v >>= 7;
        }
        data_.append(static_cast<char>(v));
    }

    void writeBytes(const QByteArray& bytes)
    {
        writeVarint(static_cast<quint64>(bytes.size()));
        data_.append(bytes);
    }

    void writeStringField(int field, const QString& s)
    {
        writeKey(field, 2);
        writeBytes(s.toUtf8());
    }

    void writeBytesField(int field, const QByteArray& bytes)
    {
        writeKey(field, 2);
        writeBytes(bytes);
    }

    void writeVarintField(int field, quint64 v)
    {
        writeKey(field, 0);
        writeVarint(v);
    }

    void writeFixed32Field(int field, quint32 v)
    {
        writeKey(field, 5);
        data_.append(reinterpret_cast<const char*>(&v), 4);
    }

    void writeFixed64Field(int field, quint64 v)
    {
        writeKey(field, 1);
        data_.append(reinterpret_cast<const char*>(&v), 8);
    }

    QByteArray take() { return data_; }

private:
    QByteArray data_;
};

qint32 zigZagDecode(quint32 n)
{
    return static_cast<qint32>((n >> 1) ^ (~(n & 1) + 1));
}

quint32 zigZagEncode(qint32 n)
{
    return (static_cast<quint32>(n) << 1) ^ static_cast<quint32>(n >> 31);
}

Coordinate mapTileCoord(double x, double y, quint32 extent, const Extent& tileExtent, bool map)
{
    if (!map || !tileExtent.isValid()) {
        return Coordinate(x, y);
    }
    const double gx = tileExtent.minX + (x / extent) * tileExtent.width();
    const double gy = tileExtent.maxY - (y / extent) * tileExtent.height();
    return Coordinate(gx, gy);
}

double signedRingArea(const QVector<Coordinate>& ring)
{
    double a = 0.0;
    for (int i = 0; i + 1 < ring.size(); ++i) {
        a += ring[i].x * ring[i + 1].y - ring[i + 1].x * ring[i].y;
    }
    return 0.5 * a;
}

QVector<QVector<Coordinate>> decodeGeometryCommands(const QByteArray& geomBytes,
                                                      int geomType,
                                                      quint32 extent,
                                                      const MvtReadOptions& options)
{
    const uchar* p = reinterpret_cast<const uchar*>(geomBytes.constData());
    int pos = 0;
    const int end = geomBytes.size();
    auto readVar = [&](quint32& out) -> bool {
        out = 0;
        int shift = 0;
        while (pos < end && shift < 32) {
            const quint8 b = p[pos++];
            out |= static_cast<quint32>(b & 0x7f) << shift;
            if ((b & 0x80) == 0) {
                return true;
            }
            shift += 7;
        }
        return false;
    };

    QVector<QVector<Coordinate>> parts;
    QVector<Coordinate> current;
    qint32 cursorX = 0;
    qint32 cursorY = 0;

    while (pos < end) {
        quint32 cmdLen = 0;
        if (!readVar(cmdLen)) {
            break;
        }
        const int cmd = static_cast<int>(cmdLen & 0x7);
        const int count = static_cast<int>(cmdLen >> 3);

        if (cmd == 1) { // MoveTo
            for (int i = 0; i < count; ++i) {
                quint32 zx = 0, zy = 0;
                if (!readVar(zx) || !readVar(zy)) {
                    return parts;
                }
                cursorX += zigZagDecode(zx);
                cursorY += zigZagDecode(zy);
                if (!current.isEmpty()) {
                    parts.push_back(current);
                    current.clear();
                }
                current.push_back(mapTileCoord(cursorX, cursorY, extent, options.tileExtent,
                                               options.mapToTileExtent));
            }
        } else if (cmd == 2) { // LineTo
            for (int i = 0; i < count; ++i) {
                quint32 zx = 0, zy = 0;
                if (!readVar(zx) || !readVar(zy)) {
                    return parts;
                }
                cursorX += zigZagDecode(zx);
                cursorY += zigZagDecode(zy);
                current.push_back(mapTileCoord(cursorX, cursorY, extent, options.tileExtent,
                                               options.mapToTileExtent));
            }
        } else if (cmd == 7) { // ClosePath
            if (!current.isEmpty()) {
                if (!current.first().approximatelyEqual(current.last(), 1e-9)) {
                    current.push_back(current.first());
                }
            }
            Q_UNUSED(count);
        } else {
            break;
        }
    }
    if (!current.isEmpty()) {
        parts.push_back(current);
    }

    if (geomType == 3 && parts.size() > 1) {
        // Ensure exterior is first by absolute area; holes opposite orientation.
        std::sort(parts.begin(), parts.end(), [](const QVector<Coordinate>& a,
                                                 const QVector<Coordinate>& b) {
            return std::abs(signedRingArea(a)) > std::abs(signedRingArea(b));
        });
    }
    return parts;
}

QByteArray encodeGeometryCommands(const QVector<QVector<Coordinate>>& parts, int geomType)
{
    QByteArray out;
    auto appendVar = [&](quint32 v) {
        while (v >= 0x80) {
            out.append(static_cast<char>((v & 0x7f) | 0x80));
            v >>= 7;
        }
        out.append(static_cast<char>(v));
    };

    qint32 cursorX = 0;
    qint32 cursorY = 0;
    for (int pi = 0; pi < parts.size(); ++pi) {
        const QVector<Coordinate>& ring = parts[pi];
        if (ring.isEmpty()) {
            continue;
        }
        int n = ring.size();
        if (geomType == 3 && n >= 2 && ring.first().approximatelyEqual(ring.last(), 1e-9)) {
            --n; // exclude closing vertex for encoding
        }
        if (n <= 0) {
            continue;
        }

        // MoveTo 1
        appendVar((1u << 3) | 1u);
        const qint32 x0 = static_cast<qint32>(std::lround(ring[0].x));
        const qint32 y0 = static_cast<qint32>(std::lround(ring[0].y));
        appendVar(zigZagEncode(x0 - cursorX));
        appendVar(zigZagEncode(y0 - cursorY));
        cursorX = x0;
        cursorY = y0;

        if (n > 1) {
            appendVar((static_cast<quint32>(n - 1) << 3) | 2u);
            for (int i = 1; i < n; ++i) {
                const qint32 x = static_cast<qint32>(std::lround(ring[i].x));
                const qint32 y = static_cast<qint32>(std::lround(ring[i].y));
                appendVar(zigZagEncode(x - cursorX));
                appendVar(zigZagEncode(y - cursorY));
                cursorX = x;
                cursorY = y;
            }
        }
        if (geomType == 3) {
            appendVar((1u << 3) | 7u); // ClosePath
        }
    }
    return out;
}

QVariant parseValueMessage(const QByteArray& bytes)
{
    ProtoReader r(bytes);
    while (!r.exhausted()) {
        int field = 0, wire = 0;
        if (!r.readKey(field, wire)) {
            break;
        }
        if (field == 1 && wire == 2) {
            QByteArray s;
            if (!r.readBytes(s)) {
                break;
            }
            return QString::fromUtf8(s);
        }
        if (field == 2 && wire == 5) {
            quint32 bits = 0;
            if (!r.readFixed32(bits)) {
                break;
            }
            float f = 0;
            std::memcpy(&f, &bits, 4);
            return static_cast<double>(f);
        }
        if (field == 3 && wire == 1) {
            quint64 bits = 0;
            if (!r.readFixed64(bits)) {
                break;
            }
            double d = 0;
            std::memcpy(&d, &bits, 8);
            return d;
        }
        if (field == 4 && wire == 0) {
            quint64 v = 0;
            if (!r.readVarint(v)) {
                break;
            }
            return static_cast<qint64>(v);
        }
        if (field == 5 && wire == 0) {
            quint64 v = 0;
            if (!r.readVarint(v)) {
                break;
            }
            return static_cast<quint64>(v);
        }
        if (field == 6 && wire == 0) {
            quint64 v = 0;
            if (!r.readVarint(v)) {
                break;
            }
            const qint64 n = static_cast<qint64>((v >> 1) ^ (~(v & 1) + 1));
            return n;
        }
        if (field == 7 && wire == 0) {
            quint64 v = 0;
            if (!r.readVarint(v)) {
                break;
            }
            return v != 0;
        }
        if (!r.skip(wire)) {
            break;
        }
    }
    return {};
}

QByteArray encodeValueMessage(const QVariant& v)
{
    ProtoWriter w;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const int typeId = maplite::qt::variantTypeId(v);
#else
    const int typeId = static_cast<int>(v.type());
#endif
    if (v.userType() == QMetaType::QString
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        || v.type() == QVariant::String
#endif
    ) {
        w.writeStringField(1, v.toString());
    } else if (v.userType() == QMetaType::Bool
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
               || v.type() == QVariant::Bool
#endif
    ) {
        w.writeVarintField(7, v.toBool() ? 1 : 0);
    } else if (v.userType() == QMetaType::Double || v.userType() == QMetaType::Float
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
               || v.type() == QVariant::Double
#endif
    ) {
        if (v.userType() == QMetaType::Float) {
            float f = v.toFloat();
            quint32 bits = 0;
            std::memcpy(&bits, &f, 4);
            w.writeFixed32Field(2, bits);
        } else {
            double d = v.toDouble();
            quint64 bits = 0;
            std::memcpy(&bits, &d, 8);
            w.writeFixed64Field(3, bits);
        }
    } else if (v.canConvert<qint64>() && (v.userType() == QMetaType::Int || v.userType() == QMetaType::LongLong
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
                                         || v.type() == QVariant::Int || v.type() == QVariant::LongLong
#endif
                                         )) {
        const qint64 n = v.toLongLong();
        const quint64 zz = (static_cast<quint64>(n) << 1) ^ static_cast<quint64>(n >> 63);
        w.writeVarintField(6, zz);
    } else if (v.canConvert<QString>()) {
        w.writeStringField(1, v.toString());
    }
    Q_UNUSED(typeId);
    return w.take();
}

std::shared_ptr<Feature> parseFeature(const QByteArray& bytes,
                                       const QStringList& keys,
                                       const QVector<QVariant>& values,
                                       quint32 extent,
                                       const MvtReadOptions& options,
                                       const QString& layerName)
{
    ProtoReader r(bytes);
    quint64 id = 0;
    bool hasId = false;
    QVector<quint32> tags;
    int geomType = 0;
    QByteArray geom;

    while (!r.exhausted()) {
        int field = 0, wire = 0;
        if (!r.readKey(field, wire)) {
            break;
        }
        if (field == 1 && wire == 0) {
            if (!r.readVarint(id)) {
                break;
            }
            hasId = true;
        } else if (field == 2 && wire == 2) {
            QByteArray tagBytes;
            if (!r.readBytes(tagBytes)) {
                break;
            }
            ProtoReader tr(tagBytes);
            // tags are packed varints OR repeated — MVT uses packed in practice as bytes of varints
            const uchar* p = reinterpret_cast<const uchar*>(tagBytes.constData());
            int pos = 0;
            while (pos < tagBytes.size()) {
                quint32 v = 0;
                int shift = 0;
                bool ok = false;
                while (pos < tagBytes.size() && shift < 32) {
                    const quint8 b = p[pos++];
                    v |= static_cast<quint32>(b & 0x7f) << shift;
                    if ((b & 0x80) == 0) {
                        ok = true;
                        break;
                    }
                    shift += 7;
                }
                if (!ok) {
                    break;
                }
                tags.push_back(v);
            }
        } else if (field == 3 && wire == 0) {
            quint64 t = 0;
            if (!r.readVarint(t)) {
                break;
            }
            geomType = static_cast<int>(t);
        } else if (field == 4 && wire == 2) {
            if (!r.readBytes(geom)) {
                break;
            }
        } else if (!r.skip(wire)) {
            break;
        }
    }

    QVariantMap props;
    for (int i = 0; i + 1 < tags.size(); i += 2) {
        const int ki = static_cast<int>(tags[i]);
        const int vi = static_cast<int>(tags[i + 1]);
        if (ki >= 0 && ki < keys.size() && vi >= 0 && vi < values.size()) {
            props.insert(keys[ki], values[vi]);
        }
    }
    props.insert(QStringLiteral("sourceLayer"), layerName);

    const auto parts = decodeGeometryCommands(geom, geomType, extent, options);
    std::shared_ptr<geom::Geometry> geometry;
    if (geomType == 1 && !parts.isEmpty() && !parts.first().isEmpty()) {
        geometry = std::make_shared<geom::Point>(parts.first().first());
    } else if (geomType == 2 && !parts.isEmpty()) {
        geometry = std::make_shared<geom::LineString>(parts.first());
    } else if (geomType == 3 && !parts.isEmpty()) {
        auto poly = std::make_shared<geom::Polygon>(parts);
        poly->closeRings();
        geometry = poly;
    }

    auto feature = std::make_shared<Feature>();
    if (hasId) {
        feature->setId(QString::number(id));
    } else {
        feature->setId(options.idPrefix + QUuid::createUuid().toString(QUuid::WithoutBraces));
    }
    feature->setGeometry(geometry);
    feature->setProperties(props);
    return feature;
}

MvtLayer parseLayer(const QByteArray& bytes, const MvtReadOptions& options)
{
    ProtoReader r(bytes);
    MvtLayer layer;
    QStringList keys;
    QVector<QVariant> values;
    QVector<QByteArray> featureMsgs;

    while (!r.exhausted()) {
        int field = 0, wire = 0;
        if (!r.readKey(field, wire)) {
            break;
        }
        if (field == 1 && wire == 2) {
            QByteArray name;
            if (!r.readBytes(name)) {
                break;
            }
            layer.name = QString::fromUtf8(name);
        } else if (field == 2 && wire == 2) {
            QByteArray feat;
            if (!r.readBytes(feat)) {
                break;
            }
            featureMsgs.push_back(feat);
        } else if (field == 3 && wire == 2) {
            QByteArray key;
            if (!r.readBytes(key)) {
                break;
            }
            keys.push_back(QString::fromUtf8(key));
        } else if (field == 4 && wire == 2) {
            QByteArray val;
            if (!r.readBytes(val)) {
                break;
            }
            values.push_back(parseValueMessage(val));
        } else if (field == 5 && wire == 0) {
            quint64 e = 0;
            if (!r.readVarint(e)) {
                break;
            }
            layer.extent = static_cast<quint32>(e);
        } else if (!r.skip(wire)) {
            break;
        }
    }

    for (const QByteArray& feat : featureMsgs) {
        layer.features.push_back(
            parseFeature(feat, keys, values, layer.extent, options, layer.name));
    }
    return layer;
}

QByteArray encodeFeature(const Feature& feature,
                         const QStringList& keys,
                         const QVector<QVariant>& values,
                         int geomType,
                         const QVector<QVector<Coordinate>>& parts)
{
    ProtoWriter w;
    bool ok = false;
    const quint64 id = feature.id().toULongLong(&ok);
    if (ok) {
        w.writeVarintField(1, id);
    }

    // tags
    QByteArray tags;
    auto appendVar = [&](quint32 v) {
        while (v >= 0x80) {
            tags.append(static_cast<char>((v & 0x7f) | 0x80));
            v >>= 7;
        }
        tags.append(static_cast<char>(v));
    };
    for (auto it = feature.properties().begin(); it != feature.properties().end(); ++it) {
        if (it.key() == QLatin1String("sourceLayer")) {
            continue;
        }
        const int ki = keys.indexOf(it.key());
        const int vi = values.indexOf(it.value());
        if (ki < 0 || vi < 0) {
            continue;
        }
        appendVar(static_cast<quint32>(ki));
        appendVar(static_cast<quint32>(vi));
    }
    if (!tags.isEmpty()) {
        w.writeBytesField(2, tags);
    }

    w.writeVarintField(3, static_cast<quint64>(geomType));
    w.writeBytesField(4, encodeGeometryCommands(parts, geomType));
    return w.take();
}

QByteArray encodeLayer(const MvtLayer& layer)
{
    QStringList keys;
    QVector<QVariant> values;
    for (const auto& f : layer.features) {
        if (!f) {
            continue;
        }
        for (auto it = f->properties().begin(); it != f->properties().end(); ++it) {
            if (it.key() == QLatin1String("sourceLayer")) {
                continue;
            }
            if (!keys.contains(it.key())) {
                keys.push_back(it.key());
            }
            if (!values.contains(it.value())) {
                values.push_back(it.value());
            }
        }
    }

    ProtoWriter w;
    w.writeStringField(1, layer.name);
    for (const auto& f : layer.features) {
        if (!f || !f->geometry()) {
            continue;
        }
        int geomType = 0;
        QVector<QVector<Coordinate>> parts;
        switch (f->geometry()->type()) {
        case GeometryType::Point: {
            geomType = 1;
            const auto* p = static_cast<const geom::Point*>(f->geometry().get());
            parts.push_back({p->coordinate()});
            break;
        }
        case GeometryType::LineString: {
            geomType = 2;
            const auto* l = static_cast<const geom::LineString*>(f->geometry().get());
            parts.push_back(l->coordinates());
            break;
        }
        case GeometryType::Polygon: {
            geomType = 3;
            const auto* poly = static_cast<const geom::Polygon*>(f->geometry().get());
            parts = poly->rings();
            break;
        }
        default:
            continue;
        }
        w.writeBytesField(2, encodeFeature(*f, keys, values, geomType, parts));
    }
    for (const QString& k : keys) {
        w.writeStringField(3, k);
    }
    for (const QVariant& v : values) {
        w.writeBytesField(4, encodeValueMessage(v));
    }
    w.writeVarintField(5, layer.extent);
    return w.take();
}

} // namespace

MvtTile MvtFormat::readTile(const QByteArray& data, const MvtReadOptions& options) const
{
    MvtTile tile;
    const QByteArray raw = gzipDecompress(data);
    if (raw.isEmpty() && !data.isEmpty()) {
        return tile;
    }
    ProtoReader r(raw.isEmpty() ? data : raw);
    while (!r.exhausted()) {
        int field = 0, wire = 0;
        if (!r.readKey(field, wire)) {
            break;
        }
        if (field == 3 && wire == 2) { // Tile.layers = 3
            QByteArray layerBytes;
            if (!r.readBytes(layerBytes)) {
                break;
            }
            tile.layers.push_back(parseLayer(layerBytes, options));
        } else if (!r.skip(wire)) {
            break;
        }
    }
    return tile;
}

QByteArray MvtFormat::writeTile(const MvtTile& tile, bool gzipCompressFlag) const
{
    ProtoWriter w;
    for (const MvtLayer& layer : tile.layers) {
        w.writeBytesField(3, encodeLayer(layer));
    }
    const QByteArray raw = w.take();
    return gzipCompressFlag ? gzipCompress(raw) : raw;
}

QVector<std::shared_ptr<Feature>> MvtFormat::readFeatures(const QByteArray& data,
                                                          const MvtReadOptions& options) const
{
    QVector<std::shared_ptr<Feature>> out;
    const MvtTile tile = readTile(data, options);
    for (const MvtLayer& layer : tile.layers) {
        for (const auto& f : layer.features) {
            out.push_back(f);
        }
    }
    return out;
}

} // namespace format
} // namespace maplite
