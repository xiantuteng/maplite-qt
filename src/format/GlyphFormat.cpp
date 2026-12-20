#include "maplite/format/GlyphFormat.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace maplite {
namespace format {
namespace {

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

QByteArray gzipCompressData(const QByteArray& data)
{
    z_stream strm;
    std::memset(&strm, 0, sizeof(strm));
    if (deflateInit2(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8,
                     Z_DEFAULT_STRATEGY)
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
        if (!readVarint(len) || pos_ + static_cast<qint64>(len) > data_.size()) {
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

double smoothstep(double edge0, double edge1, double x)
{
    const double denom = edge1 - edge0;
    if (std::abs(denom) < 1e-9) {
        return x >= edge1 ? 1.0 : 0.0;
    }
    const double t = std::clamp((x - edge0) / denom, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

Glyph decodeGlyph(const QByteArray& bytes)
{
    Glyph g;
    ProtoReader r(bytes);
    while (!r.exhausted()) {
        int field = 0;
        int wire = 0;
        if (!r.readKey(field, wire)) {
            break;
        }
        if (field == 1 && wire == 0) {
            quint64 v = 0;
            if (r.readVarint(v)) {
                g.id = static_cast<quint32>(v);
            }
        } else if (field == 2 && wire == 2) {
            r.readBytes(g.bitmap);
        } else if (field == 3 && wire == 0) {
            quint64 v = 0;
            if (r.readVarint(v)) {
                g.width = static_cast<quint32>(v);
            }
        } else if (field == 4 && wire == 0) {
            quint64 v = 0;
            if (r.readVarint(v)) {
                g.height = static_cast<quint32>(v);
            }
        } else if (field == 5 && wire == 0) {
            quint64 v = 0;
            if (r.readVarint(v)) {
                g.left = zigZagDecode(static_cast<quint32>(v));
            }
        } else if (field == 6 && wire == 0) {
            quint64 v = 0;
            if (r.readVarint(v)) {
                g.top = zigZagDecode(static_cast<quint32>(v));
            }
        } else if (field == 7 && wire == 0) {
            quint64 v = 0;
            if (r.readVarint(v)) {
                g.advance = static_cast<quint32>(v);
            }
        } else if (!r.skip(wire)) {
            break;
        }
    }
    return g;
}

FontStack decodeFontStack(const QByteArray& bytes)
{
    FontStack stack;
    ProtoReader r(bytes);
    while (!r.exhausted()) {
        int field = 0;
        int wire = 0;
        if (!r.readKey(field, wire)) {
            break;
        }
        if (field == 1 && wire == 2) {
            QByteArray v;
            if (r.readBytes(v)) {
                stack.name = QString::fromUtf8(v);
            }
        } else if (field == 2 && wire == 2) {
            QByteArray v;
            if (r.readBytes(v)) {
                stack.range = QString::fromUtf8(v);
            }
        } else if (field == 3 && wire == 2) {
            QByteArray v;
            if (r.readBytes(v)) {
                stack.glyphs.append(decodeGlyph(v));
            }
        } else if (!r.skip(wire)) {
            break;
        }
    }
    return stack;
}

} // namespace

const Glyph* GlyphsPbf::findGlyph(quint32 codePoint) const
{
    for (const FontStack& stack : stacks) {
        for (const Glyph& g : stack.glyphs) {
            if (g.id == codePoint) {
                return &g;
            }
        }
    }
    return nullptr;
}

GlyphsPbf GlyphFormat::readGlyphs(const QByteArray& data) const
{
    GlyphsPbf out;
    if (data.isEmpty()) {
        return out;
    }
    const QByteArray payload = gzipDecompress(data);
    if (payload.isEmpty()) {
        return out;
    }

    ProtoReader r(payload);
    while (!r.exhausted()) {
        int field = 0;
        int wire = 0;
        if (!r.readKey(field, wire)) {
            break;
        }
        if (field == 1 && wire == 2) {
            QByteArray v;
            if (r.readBytes(v)) {
                out.stacks.append(decodeFontStack(v));
            }
        } else if (!r.skip(wire)) {
            break;
        }
    }
    return out;
}

QByteArray GlyphFormat::writeGlyphs(const GlyphsPbf& glyphs, bool gzipCompress) const
{
    ProtoWriter root;
    for (const FontStack& stack : glyphs.stacks) {
        ProtoWriter sw;
        sw.writeStringField(1, stack.name);
        sw.writeStringField(2, stack.range);
        for (const Glyph& g : stack.glyphs) {
            ProtoWriter gw;
            gw.writeVarintField(1, g.id);
            if (!g.bitmap.isEmpty()) {
                gw.writeBytesField(2, g.bitmap);
            }
            gw.writeVarintField(3, g.width);
            gw.writeVarintField(4, g.height);
            gw.writeVarintField(5, zigZagEncode(g.left));
            gw.writeVarintField(6, zigZagEncode(g.top));
            gw.writeVarintField(7, g.advance);
            sw.writeBytesField(3, gw.take());
        }
        root.writeBytesField(1, sw.take());
    }
    const QByteArray raw = root.take();
    return gzipCompress ? gzipCompressData(raw) : raw;
}

QImage GlyphFormat::rasterizeSdfGlyph(const Glyph& glyph,
                                      const QColor& fillColor,
                                      const QColor& haloColor,
                                      double threshold,
                                      double haloWidth,
                                      int buffer)
{
    if (!glyph.hasBitmap(buffer)) {
        return QImage();
    }
    const int bmpW = static_cast<int>(glyph.width) + 2 * buffer;
    const int bmpH = static_cast<int>(glyph.height) + 2 * buffer;
    QImage img(bmpW, bmpH, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);

    const double edgeSoftness = 0.08;
    const bool drawHalo = haloColor.alpha() > 0 && haloWidth > 0.0;
    const double haloStart = std::max(0.0, threshold - haloWidth);

    for (int y = 0; y < bmpH; ++y) {
        const uchar* srcRow = reinterpret_cast<const uchar*>(glyph.bitmap.constData() + y * bmpW);
        uchar* dstRow = img.scanLine(y);
        for (int x = 0; x < bmpW; ++x) {
            const double dist = static_cast<double>(srcRow[x]) / 255.0;
            const double fillAlpha = smoothstep(threshold - edgeSoftness, threshold + edgeSoftness, dist)
                * fillColor.alphaF();
            uchar* px = dstRow + x * 4;

            if (!drawHalo) {
                if (fillAlpha > 0.0) {
                    px[0] = static_cast<uchar>(fillColor.red());
                    px[1] = static_cast<uchar>(fillColor.green());
                    px[2] = static_cast<uchar>(fillColor.blue());
                    px[3] = static_cast<uchar>(std::lround(fillAlpha * 255.0));
                }
                continue;
            }

            const double haloAlpha = smoothstep(haloStart - edgeSoftness, haloStart + edgeSoftness, dist)
                * haloColor.alphaF();
            const double outAlpha = fillAlpha + haloAlpha * (1.0 - fillAlpha);
            if (outAlpha <= 0.0) {
                continue;
            }
            const double r = (fillColor.red() * fillAlpha + haloColor.red() * haloAlpha * (1.0 - fillAlpha))
                / outAlpha;
            const double g = (fillColor.green() * fillAlpha + haloColor.green() * haloAlpha * (1.0 - fillAlpha))
                / outAlpha;
            const double b = (fillColor.blue() * fillAlpha + haloColor.blue() * haloAlpha * (1.0 - fillAlpha))
                / outAlpha;
            px[0] = static_cast<uchar>(std::lround(r));
            px[1] = static_cast<uchar>(std::lround(g));
            px[2] = static_cast<uchar>(std::lround(b));
            px[3] = static_cast<uchar>(std::lround(outAlpha * 255.0));
        }
    }
    return img;
}

} // namespace format
} // namespace maplite
