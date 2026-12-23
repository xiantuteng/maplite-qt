#include "maplite/source/Tiles3D/TileContent.h"

#include "maplite/source/Tiles3D/GltfLoader.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace maplite {
namespace source {
namespace {

constexpr int kMaxPointsPerTile = 5000000;

quint32 u32(const QByteArray& d, int off, bool* ok = nullptr)
{
    if (ok) *ok = false;
    if (off < 0 || off + 4 > d.size()) return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(d.constData() + off);
    if (ok) *ok = true;
    return static_cast<quint32>(p[0]) | (static_cast<quint32>(p[1]) << 8)
        | (static_cast<quint32>(p[2]) << 16) | (static_cast<quint32>(p[3]) << 24);
}

quint16 u16(const QByteArray& d, int off, bool* ok = nullptr)
{
    if (ok) *ok = false;
    if (off < 0 || off + 2 > d.size()) return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(d.constData() + off);
    if (ok) *ok = true;
    return static_cast<quint16>(p[0] | (p[1] << 8));
}

float f32(const QByteArray& d, int off, bool* ok = nullptr)
{
    if (ok) *ok = false;
    if (off < 0 || off + 4 > d.size()) return 0.f;
    float v = 0.f;
    std::memcpy(&v, d.constData() + off, 4);
    if (ok) *ok = true;
    return v;
}

double f64(const QByteArray& d, int off, bool* ok = nullptr)
{
    if (ok) *ok = false;
    if (off < 0 || off + 8 > d.size()) return 0.0;
    double v = 0.0;
    std::memcpy(&v, d.constData() + off, 8);
    if (ok) *ok = true;
    return v;
}

bool parseJsonObject(const QByteArray& bytes, QJsonObject& out, QString* error)
{
    if (bytes.trimmed().isEmpty()) {
        out = QJsonObject{};
        return true;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("invalid feature table JSON: %1").arg(pe.errorString());
        return false;
    }
    out = doc.object();
    return true;
}

bool readVec3Array(const QByteArray& bin, int byteOffset, int count, std::vector<float>& out)
{
    if (byteOffset < 0 || count < 0 || static_cast<qint64>(byteOffset) + static_cast<qint64>(count) * 12 > bin.size()) {
        return false;
    }
    out.resize(static_cast<size_t>(count) * 3);
    for (int i = 0; i < count; ++i) {
        const int off = byteOffset + i * 12;
        bool ok = false;
        out[static_cast<size_t>(i) * 3 + 0] = f32(bin, off, &ok);
        out[static_cast<size_t>(i) * 3 + 1] = f32(bin, off + 4, &ok);
        out[static_cast<size_t>(i) * 3 + 2] = f32(bin, off + 8, &ok);
        if (!ok) return false;
    }
    return true;
}

Mat4d quatScaleTranslate(double qx, double qy, double qz, double qw,
                         double sx, double sy, double sz,
                         double tx, double ty, double tz)
{
    const double len = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    if (len > 1e-12) {
        qx /= len; qy /= len; qz /= len; qw /= len;
    } else {
        qx = qy = qz = 0.0;
        qw = 1.0;
    }
    const double r00 = 1.0 - 2.0 * (qy * qy + qz * qz);
    const double r01 = 2.0 * (qx * qy - qz * qw);
    const double r02 = 2.0 * (qx * qz + qy * qw);
    const double r10 = 2.0 * (qx * qy + qz * qw);
    const double r11 = 1.0 - 2.0 * (qx * qx + qz * qz);
    const double r12 = 2.0 * (qy * qz - qx * qw);
    const double r20 = 2.0 * (qx * qz - qy * qw);
    const double r21 = 2.0 * (qy * qz + qx * qw);
    const double r22 = 1.0 - 2.0 * (qx * qx + qy * qy);
    Mat4d out;
    out.m[0] = r00 * sx; out.m[1] = r10 * sx; out.m[2] = r20 * sx; out.m[3] = 0.0;
    out.m[4] = r01 * sy; out.m[5] = r11 * sy; out.m[6] = r21 * sy; out.m[7] = 0.0;
    out.m[8] = r02 * sz; out.m[9] = r12 * sz; out.m[10] = r22 * sz; out.m[11] = 0.0;
    out.m[12] = tx; out.m[13] = ty; out.m[14] = tz; out.m[15] = 1.0;
    return out;
}

QByteArray loadExternalBytes(const QUrl& url, const GltfLoadOptions& options)
{
    if (options.resolveResource) {
        const QByteArray b = options.resolveResource(url);
        if (!b.isEmpty()) return b;
    }
    if (url.isLocalFile()) {
        QFile f(url.toLocalFile());
        if (f.open(QIODevice::ReadOnly)) return f.readAll();
    }
    return {};
}

bool parseB3dm(const QByteArray& data, const QUrl& contentUrl,
               QSharedPointer<Tile3DContent>& out, QString* error,
               const GltfLoadOptions& options)
{
    if (data.size() < 28) {
        if (error) *error = QStringLiteral("b3dm too short");
        return false;
    }
    const quint32 version = u32(data, 4);
    const quint32 byteLength = u32(data, 8);
    const int ftJsonLen = static_cast<int>(u32(data, 12));
    const int ftBinLen = static_cast<int>(u32(data, 16));
    const int btJsonLen = static_cast<int>(u32(data, 20));
    const int btBinLen = static_cast<int>(u32(data, 24));
    if (version != 1) {
        if (error) *error = QStringLiteral("unsupported b3dm version");
        return false;
    }
    const qint64 total = 28LL + ftJsonLen + ftBinLen + btJsonLen + btBinLen;
    if (ftJsonLen < 0 || ftBinLen < 0 || btJsonLen < 0 || btBinLen < 0
        || total > data.size() || byteLength > static_cast<quint32>(data.size())) {
        if (error) *error = QStringLiteral("b3dm lengths out of range");
        return false;
    }
    const QByteArray ftJson = data.mid(28, ftJsonLen);
    QJsonObject ft;
    if (!parseJsonObject(ftJson, ft, error)) return false;
    const int payloadOffset = static_cast<int>(total);
    const QByteArray glb = data.mid(payloadOffset);
    if (!parseGlb(glb, contentUrl, out, error, options)) {
        return false;
    }
    const QJsonArray rtc = ft.value(QStringLiteral("RTC_CENTER")).toArray();
    if (rtc.size() >= 3) {
        const Mat4d t = Mat4d::translate(rtc.at(0).toDouble(), rtc.at(1).toDouble(),
                                         rtc.at(2).toDouble());
        out->contentToTile = t * out->contentToTile;
    }
    return true;
}

bool parseI3dm(const QByteArray& data, const QUrl& contentUrl,
               QSharedPointer<Tile3DContent>& out, QString* error,
               const GltfLoadOptions& options)
{
    if (data.size() < 32) {
        if (error) *error = QStringLiteral("i3dm too short");
        return false;
    }
    const quint32 version = u32(data, 4);
    const quint32 byteLength = u32(data, 8);
    const int ftJsonLen = static_cast<int>(u32(data, 12));
    const int ftBinLen = static_cast<int>(u32(data, 16));
    const int btJsonLen = static_cast<int>(u32(data, 20));
    const int btBinLen = static_cast<int>(u32(data, 24));
    const quint32 gltfFormat = u32(data, 28);
    if (version != 1) {
        if (error) *error = QStringLiteral("unsupported i3dm version");
        return false;
    }
    const qint64 total = 32LL + ftJsonLen + ftBinLen + btJsonLen + btBinLen;
    if (ftJsonLen < 0 || ftBinLen < 0 || btJsonLen < 0 || btBinLen < 0
        || total > data.size() || byteLength > static_cast<quint32>(data.size())) {
        if (error) *error = QStringLiteral("i3dm lengths out of range");
        return false;
    }
    const QByteArray ftJson = data.mid(32, ftJsonLen);
    const QByteArray ftBin = data.mid(32 + ftJsonLen, ftBinLen);
    QJsonObject ft;
    if (!parseJsonObject(ftJson, ft, error)) return false;
    const int instances = ft.value(QStringLiteral("INSTANCES")).toInt(0);
    if (instances <= 0 || instances > 1000000) {
        if (error) *error = QStringLiteral("i3dm INSTANCES invalid");
        return false;
    }

    QByteArray glb;
    if (gltfFormat == 1) {
        glb = data.mid(static_cast<int>(total));
    } else {
        QString uri = ft.value(QStringLiteral("GLTF_URI")).toString();
        if (uri.isEmpty()) uri = ft.value(QStringLiteral("gltfUri")).toString();
        if (!uri.isEmpty()) {
            glb = loadExternalBytes(contentUrl.resolved(QUrl(uri)), options);
        }
        if (glb.isEmpty()) {
            const QByteArray tail = data.mid(static_cast<int>(total));
            if (tail.startsWith("glTF")) glb = tail;
        }
        if (glb.isEmpty()) {
            if (error) *error = QStringLiteral("i3dm external glTF URI missing");
            return false;
        }
    }
    if (!parseGlb(glb, contentUrl, out, error, options)) {
        return false;
    }
    out->kind = Tile3DContent::Kind::Instanced;

    const QJsonArray rtc = ft.value(QStringLiteral("RTC_CENTER")).toArray();
    const Mat4d rtcT = rtc.size() >= 3
        ? Mat4d::translate(rtc.at(0).toDouble(), rtc.at(1).toDouble(), rtc.at(2).toDouble())
        : Mat4d::identity();

    std::vector<float> positions;
    const QJsonObject posObj = ft.value(QStringLiteral("POSITION")).toObject();
    if (!posObj.isEmpty()) {
        const int off = posObj.value(QStringLiteral("byteOffset")).toInt(0);
        if (!readVec3Array(ftBin, off, instances, positions)) {
            if (error) *error = QStringLiteral("i3dm POSITION out of range");
            return false;
        }
    } else {
        positions.assign(static_cast<size_t>(instances) * 3, 0.f);
    }

    std::vector<float> scales;
    const QJsonObject scaleObj = ft.value(QStringLiteral("SCALE")).toObject();
    bool hasScale = false;
    if (!scaleObj.isEmpty()) {
        const int off = scaleObj.value(QStringLiteral("byteOffset")).toInt(0);
        hasScale = readVec3Array(ftBin, off, instances, scales);
    }
    std::vector<float> rotations;
    const QJsonObject rotObj = ft.value(QStringLiteral("ROTATION")).toObject();
    bool hasRot = false;
    if (!rotObj.isEmpty()) {
        const int off = rotObj.value(QStringLiteral("byteOffset")).toInt(0);
        if (off >= 0 && static_cast<qint64>(off) + static_cast<qint64>(instances) * 16 <= ftBin.size()) {
            rotations.resize(static_cast<size_t>(instances) * 4);
            for (int i = 0; i < instances; ++i) {
                for (int c = 0; c < 4; ++c) {
                    rotations[static_cast<size_t>(i) * 4 + c] = f32(ftBin, off + i * 16 + c * 4);
                }
            }
            hasRot = true;
        }
    }

    out->instanceTransforms.clear();
    out->instanceTransforms.reserve(static_cast<size_t>(instances));
    for (int i = 0; i < instances; ++i) {
        const double tx = positions[static_cast<size_t>(i) * 3 + 0];
        const double ty = positions[static_cast<size_t>(i) * 3 + 1];
        const double tz = positions[static_cast<size_t>(i) * 3 + 2];
        const double sx = hasScale ? scales[static_cast<size_t>(i) * 3 + 0] : 1.0;
        const double sy = hasScale ? scales[static_cast<size_t>(i) * 3 + 1] : 1.0;
        const double sz = hasScale ? scales[static_cast<size_t>(i) * 3 + 2] : 1.0;
        const double qx = hasRot ? rotations[static_cast<size_t>(i) * 4 + 0] : 0.0;
        const double qy = hasRot ? rotations[static_cast<size_t>(i) * 4 + 1] : 0.0;
        const double qz = hasRot ? rotations[static_cast<size_t>(i) * 4 + 2] : 0.0;
        const double qw = hasRot ? rotations[static_cast<size_t>(i) * 4 + 3] : 1.0;
        const Mat4d local = quatScaleTranslate(qx, qy, qz, qw, sx, sy, sz, tx, ty, tz);
        out->instanceTransforms.push_back(rtcT * local);
    }
    return true;
}

bool parsePnts(const QByteArray& data, const QUrl& contentUrl,
               QSharedPointer<Tile3DContent>& out, QString* error,
               const GltfLoadOptions& options)
{
    Q_UNUSED(contentUrl);
    Q_UNUSED(options);
    if (data.size() < 28) {
        if (error) *error = QStringLiteral("pnts too short");
        return false;
    }
    const quint32 version = u32(data, 4);
    const quint32 byteLength = u32(data, 8);
    const int ftJsonLen = static_cast<int>(u32(data, 12));
    const int ftBinLen = static_cast<int>(u32(data, 16));
    const int btJsonLen = static_cast<int>(u32(data, 20));
    const int btBinLen = static_cast<int>(u32(data, 24));
    if (version != 1) {
        if (error) *error = QStringLiteral("unsupported pnts version");
        return false;
    }
    const qint64 total = 28LL + ftJsonLen + ftBinLen + btJsonLen + btBinLen;
    if (ftJsonLen < 0 || ftBinLen < 0 || btJsonLen < 0 || btBinLen < 0
        || total > data.size() || byteLength > static_cast<quint32>(data.size())) {
        if (error) *error = QStringLiteral("pnts lengths out of range");
        return false;
    }
    const QByteArray ftJson = data.mid(28, ftJsonLen);
    const QByteArray ftBin = data.mid(28 + ftJsonLen, ftBinLen);
    QJsonObject ft;
    if (!parseJsonObject(ftJson, ft, error)) return false;
    const int count = ft.value(QStringLiteral("POINTS_LENGTH")).toInt(0);
    if (count <= 0 || count > kMaxPointsPerTile) {
        if (error) *error = QStringLiteral("pnts POINTS_LENGTH invalid or exceeds limit");
        return false;
    }

    out = QSharedPointer<Tile3DContent>::create();
    out->kind = Tile3DContent::Kind::PointCloud;
    out->points.resize(static_cast<size_t>(count));

    std::vector<float> positions;
    if (ft.contains(QStringLiteral("POSITION"))) {
        const QJsonObject po = ft.value(QStringLiteral("POSITION")).toObject();
        const int off = po.value(QStringLiteral("byteOffset")).toInt(0);
        if (!readVec3Array(ftBin, off, count, positions)) {
            if (error) *error = QStringLiteral("pnts POSITION out of range");
            return false;
        }
    } else if (ft.contains(QStringLiteral("POSITION_QUANTIZED"))) {
        const QJsonObject po = ft.value(QStringLiteral("POSITION_QUANTIZED")).toObject();
        const int off = po.value(QStringLiteral("byteOffset")).toInt(0);
        if (off < 0 || static_cast<qint64>(off) + static_cast<qint64>(count) * 6 > ftBin.size()) {
            if (error) *error = QStringLiteral("pnts POSITION_QUANTIZED out of range");
            return false;
        }
        const QJsonArray qoff = ft.value(QStringLiteral("QUANTIZED_VOLUME_OFFSET")).toArray();
        const QJsonArray qscale = ft.value(QStringLiteral("QUANTIZED_VOLUME_SCALE")).toArray();
        const double ox = qoff.size() >= 3 ? qoff.at(0).toDouble() : 0.0;
        const double oy = qoff.size() >= 3 ? qoff.at(1).toDouble() : 0.0;
        const double oz = qoff.size() >= 3 ? qoff.at(2).toDouble() : 0.0;
        const double sx = qscale.size() >= 3 ? qscale.at(0).toDouble() : 1.0;
        const double sy = qscale.size() >= 3 ? qscale.at(1).toDouble() : 1.0;
        const double sz = qscale.size() >= 3 ? qscale.at(2).toDouble() : 1.0;
        positions.resize(static_cast<size_t>(count) * 3);
        for (int i = 0; i < count; ++i) {
            bool ok = false;
            const quint16 x = u16(ftBin, off + i * 6, &ok);
            const quint16 y = u16(ftBin, off + i * 6 + 2, &ok);
            const quint16 z = u16(ftBin, off + i * 6 + 4, &ok);
            if (!ok) {
                if (error) *error = QStringLiteral("pnts POSITION_QUANTIZED read failed");
                return false;
            }
            positions[static_cast<size_t>(i) * 3 + 0] = static_cast<float>(ox + (x / 65535.0) * sx);
            positions[static_cast<size_t>(i) * 3 + 1] = static_cast<float>(oy + (y / 65535.0) * sy);
            positions[static_cast<size_t>(i) * 3 + 2] = static_cast<float>(oz + (z / 65535.0) * sz);
        }
    } else {
        if (error) *error = QStringLiteral("pnts missing POSITION");
        return false;
    }

    for (int i = 0; i < count; ++i) {
        Tile3DPoint& p = out->points[static_cast<size_t>(i)];
        p.px = positions[static_cast<size_t>(i) * 3 + 0];
        p.py = positions[static_cast<size_t>(i) * 3 + 1];
        p.pz = positions[static_cast<size_t>(i) * 3 + 2];
    }

    const QJsonArray constColor = ft.value(QStringLiteral("CONSTANT_COLOR")).toArray();
    if (constColor.size() >= 3) {
        const int r = static_cast<int>(constColor.at(0).toDouble());
        const int g = static_cast<int>(constColor.at(1).toDouble());
        const int b = static_cast<int>(constColor.at(2).toDouble());
        const int a = constColor.size() >= 4 ? static_cast<int>(constColor.at(3).toDouble()) : 255;
        for (Tile3DPoint& p : out->points) {
            p.r = static_cast<unsigned char>(std::clamp(r, 0, 255));
            p.g = static_cast<unsigned char>(std::clamp(g, 0, 255));
            p.b = static_cast<unsigned char>(std::clamp(b, 0, 255));
            p.a = static_cast<unsigned char>(std::clamp(a, 0, 255));
        }
    }
    if (ft.contains(QStringLiteral("RGBA"))) {
        const int off = ft.value(QStringLiteral("RGBA")).toObject().value(QStringLiteral("byteOffset")).toInt(0);
        if (off >= 0 && static_cast<qint64>(off) + static_cast<qint64>(count) * 4 <= ftBin.size()) {
            for (int i = 0; i < count; ++i) {
                Tile3DPoint& p = out->points[static_cast<size_t>(i)];
                p.r = static_cast<unsigned char>(ftBin.at(off + i * 4 + 0));
                p.g = static_cast<unsigned char>(ftBin.at(off + i * 4 + 1));
                p.b = static_cast<unsigned char>(ftBin.at(off + i * 4 + 2));
                p.a = static_cast<unsigned char>(ftBin.at(off + i * 4 + 3));
            }
        }
    } else if (ft.contains(QStringLiteral("RGB"))) {
        const int off = ft.value(QStringLiteral("RGB")).toObject().value(QStringLiteral("byteOffset")).toInt(0);
        if (off >= 0 && static_cast<qint64>(off) + static_cast<qint64>(count) * 3 <= ftBin.size()) {
            for (int i = 0; i < count; ++i) {
                Tile3DPoint& p = out->points[static_cast<size_t>(i)];
                p.r = static_cast<unsigned char>(ftBin.at(off + i * 3 + 0));
                p.g = static_cast<unsigned char>(ftBin.at(off + i * 3 + 1));
                p.b = static_cast<unsigned char>(ftBin.at(off + i * 3 + 2));
                p.a = 255;
            }
        }
    } else if (ft.contains(QStringLiteral("RGB565"))) {
        const int off = ft.value(QStringLiteral("RGB565")).toObject().value(QStringLiteral("byteOffset")).toInt(0);
        if (off >= 0 && static_cast<qint64>(off) + static_cast<qint64>(count) * 2 <= ftBin.size()) {
            for (int i = 0; i < count; ++i) {
                const quint16 v = u16(ftBin, off + i * 2);
                Tile3DPoint& p = out->points[static_cast<size_t>(i)];
                p.r = static_cast<unsigned char>(((v >> 11) & 0x1F) * 255 / 31);
                p.g = static_cast<unsigned char>(((v >> 5) & 0x3F) * 255 / 63);
                p.b = static_cast<unsigned char>((v & 0x1F) * 255 / 31);
                p.a = 255;
            }
        }
    }

    if (ft.contains(QStringLiteral("NORMAL"))) {
        const int off = ft.value(QStringLiteral("NORMAL")).toObject().value(QStringLiteral("byteOffset")).toInt(0);
        if (off >= 0 && static_cast<qint64>(off) + static_cast<qint64>(count) * 12 <= ftBin.size()) {
            for (int i = 0; i < count; ++i) {
                bool ok = false;
                const float nx = f32(ftBin, off + i * 12, &ok);
                const float ny = f32(ftBin, off + i * 12 + 4, &ok);
                const float nz = f32(ftBin, off + i * 12 + 8, &ok);
                if (!ok) break;
                Tile3DPoint& p = out->points[static_cast<size_t>(i)];
                p.nx = static_cast<signed char>(std::clamp(std::lround(nx * 127.f), -127L, 127L));
                p.ny = static_cast<signed char>(std::clamp(std::lround(ny * 127.f), -127L, 127L));
                p.nz = static_cast<signed char>(std::clamp(std::lround(nz * 127.f), -127L, 127L));
            }
        }
    }

    const QJsonArray rtc = ft.value(QStringLiteral("RTC_CENTER")).toArray();
    if (rtc.size() >= 3) {
        out->contentToTile = Mat4d::translate(rtc.at(0).toDouble(), rtc.at(1).toDouble(),
                                              rtc.at(2).toDouble());
    }
    return true;
}

bool parseCmpt(const QByteArray& data, const QUrl& contentUrl,
               QSharedPointer<Tile3DContent>& out, QString* error,
               const GltfLoadOptions& options)
{
    if (data.size() < 16) {
        if (error) *error = QStringLiteral("cmpt too short");
        return false;
    }
    const quint32 version = u32(data, 4);
    const quint32 byteLength = u32(data, 8);
    const int tilesLength = static_cast<int>(u32(data, 12));
    if (version != 1 || tilesLength < 0 || tilesLength > 100000) {
        if (error) *error = QStringLiteral("invalid cmpt header");
        return false;
    }
    if (byteLength > static_cast<quint32>(data.size())) {
        if (error) *error = QStringLiteral("cmpt byteLength exceeds data");
        return false;
    }
    out = QSharedPointer<Tile3DContent>::create();
    out->kind = Tile3DContent::Kind::Mesh;
    out->contentToTile = Mat4d::identity();
    int offset = 16;
    for (int i = 0; i < tilesLength; ++i) {
        if (offset + 12 > data.size()) {
            if (error) *error = QStringLiteral("cmpt inner tile truncated");
            return false;
        }
        const quint32 innerLen = u32(data, offset + 8);
        if (innerLen < 12 || offset + static_cast<int>(innerLen) > data.size()) {
            if (error) *error = QStringLiteral("cmpt inner tile length invalid");
            return false;
        }
        QSharedPointer<Tile3DContent> inner;
        QString innerErr;
        if (!parseTileContent(data.mid(offset, static_cast<int>(innerLen)), contentUrl,
                              inner, &innerErr, options)) {
            if (error) *error = QStringLiteral("cmpt inner tile %1: %2").arg(i).arg(innerErr);
            return false;
        }
        if (inner) {
            bakeContentTransform(*inner, inner->contentToTile);
            inner->contentToTile = Mat4d::identity();
            if (inner->kind == Tile3DContent::Kind::PointCloud && out->primitives.empty()
                && out->instanceTransforms.empty()) {
                out->kind = Tile3DContent::Kind::PointCloud;
            } else if (inner->kind == Tile3DContent::Kind::Instanced) {
                out->kind = Tile3DContent::Kind::Instanced;
            }
            for (auto& prim : inner->primitives) {
                out->primitives.push_back(std::move(prim));
            }
            for (const Mat4d& im : inner->instanceTransforms) {
                out->instanceTransforms.push_back(im);
            }
            for (auto& p : inner->points) {
                out->points.push_back(p);
            }
            for (const QString& e : inner->unsupportedExtensions) {
                out->unsupportedExtensions.push_back(e);
            }
        }
        offset += static_cast<int>(innerLen);
    }
    return true;
}

} // namespace

quint32 readU32LE(const QByteArray& data, int offset, bool* ok)
{
    return u32(data, offset, ok);
}

double readF64LE(const QByteArray& data, int offset, bool* ok)
{
    return f64(data, offset, ok);
}

void bakeContentTransform(Tile3DContent& content, const Mat4d& transform)
{
    const Mat4d inv = transform.inverse();
    auto transformNormal = [&](float nx, float ny, float nz, float& ox, float& oy, float& oz) {
        const double tx = inv.m[0] * nx + inv.m[1] * ny + inv.m[2] * nz;
        const double ty = inv.m[4] * nx + inv.m[5] * ny + inv.m[6] * nz;
        const double tz = inv.m[8] * nx + inv.m[9] * ny + inv.m[10] * nz;
        const double len = std::sqrt(tx * tx + ty * ty + tz * tz);
        if (len > 1e-12) {
            ox = static_cast<float>(tx / len);
            oy = static_cast<float>(ty / len);
            oz = static_cast<float>(tz / len);
        }
    };
    for (Tile3DMeshPrimitive& prim : content.primitives) {
        for (Tile3DVertex& v : prim.vertices) {
            const Vec3d p = transform.transformPoint({v.px, v.py, v.pz});
            v.px = static_cast<float>(p.x);
            v.py = static_cast<float>(p.y);
            v.pz = static_cast<float>(p.z);
            float nx = 0, ny = 0, nz = 0;
            transformNormal(v.nx, v.ny, v.nz, nx, ny, nz);
            v.nx = nx; v.ny = ny; v.nz = nz;
        }
        prim.bounds = {};
        for (const Tile3DVertex& v : prim.vertices) {
            prim.bounds.expand(QVector3D(v.px, v.py, v.pz));
        }
    }
    for (Tile3DPoint& p : content.points) {
        const Vec3d q = transform.transformPoint({p.px, p.py, p.pz});
        p.px = static_cast<float>(q.x);
        p.py = static_cast<float>(q.y);
        p.pz = static_cast<float>(q.z);
    }
}

bool parseTileContent(const QByteArray& data,
                      const QUrl& contentUrl,
                      QSharedPointer<Tile3DContent>& out,
                      QString* error,
                      const GltfLoadOptions& options)
{
    if (data.size() < 4) {
        if (error) *error = QStringLiteral("tile content too short");
        return false;
    }
    const QByteArray magic = data.left(4);
    bool ok = false;
    if (magic == "b3dm") {
        ok = parseB3dm(data, contentUrl, out, error, options);
    } else if (magic == "i3dm") {
        ok = parseI3dm(data, contentUrl, out, error, options);
    } else if (magic == "pnts") {
        ok = parsePnts(data, contentUrl, out, error, options);
    } else if (magic == "cmpt") {
        ok = parseCmpt(data, contentUrl, out, error, options);
    } else if (magic == "glTF") {
        ok = parseGlb(data, contentUrl, out, error, options);
    } else if (data.trimmed().startsWith('{')) {
        ok = parseGltfJson(data, QByteArray(), contentUrl, out, error, options);
    } else {
        if (error) *error = QStringLiteral("unsupported tile content magic: %1")
                                .arg(QString::fromLatin1(magic.toHex()));
        return false;
    }
    if (ok && out) {
        out->sourceUri = contentUrl.toString();
    }
    return ok;
}

} // namespace source
} // namespace maplite
