#include "maplite/source/Tiles3D/GltfLoader.h"

#include <QBuffer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>
#include <QUrl>
#include <QVector2D>
#include <QVector4D>
#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef MLQT_HAVE_DRACO
#include <draco/attributes/point_attribute.h>
#include <draco/compression/decode.h>
#include <draco/core/decoder_buffer.h>
#include <draco/mesh/mesh.h>
#endif

namespace maplite {
namespace source {
namespace {

quint32 u32At(const QByteArray& d, int off, bool* ok)
{
    if (ok) *ok = false;
    if (off < 0 || off + 4 > d.size()) {
        return 0;
    }
    const auto* p = reinterpret_cast<const unsigned char*>(d.constData() + off);
    if (ok) *ok = true;
    return static_cast<quint32>(p[0]) | (static_cast<quint32>(p[1]) << 8)
        | (static_cast<quint32>(p[2]) << 16) | (static_cast<quint32>(p[3]) << 24);
}

quint16 u16At(const QByteArray& d, int off, bool* ok)
{
    if (ok) *ok = false;
    if (off < 0 || off + 2 > d.size()) {
        return 0;
    }
    const auto* p = reinterpret_cast<const unsigned char*>(d.constData() + off);
    if (ok) *ok = true;
    return static_cast<quint16>(p[0] | (p[1] << 8));
}

float f32At(const QByteArray& d, int off, bool* ok)
{
    if (ok) *ok = false;
    if (off < 0 || off + 4 > d.size()) {
        return 0.f;
    }
    float f = 0.f;
    std::memcpy(&f, d.constData() + off, 4);
    if (ok) *ok = true;
    return f;
}

double f64At(const QByteArray& d, int off, bool* ok)
{
    if (ok) *ok = false;
    if (off < 0 || off + 8 > d.size()) {
        return 0.0;
    }
    double v = 0.0;
    std::memcpy(&v, d.constData() + off, 8);
    if (ok) *ok = true;
    return v;
}

bool decodeDataUri(const QString& uri, QByteArray& out)
{
    if (!uri.startsWith(QLatin1String("data:"), Qt::CaseInsensitive)) {
        return false;
    }
    const int comma = uri.indexOf(QLatin1Char(','));
    if (comma < 0) {
        return false;
    }
    const QString meta = uri.mid(5, comma - 5);
    const QString payload = uri.mid(comma + 1);
    if (meta.contains(QLatin1String(";base64"), Qt::CaseInsensitive)) {
        out = QByteArray::fromBase64(payload.toLatin1());
    } else {
        out = QUrl::fromPercentEncoding(payload.toUtf8()).toUtf8();
    }
    return true;
}

QByteArray loadExternal(const QUrl& url, const GltfLoadOptions& options)
{
    if (options.resolveResource) {
        const QByteArray b = options.resolveResource(url);
        if (!b.isEmpty()) {
            return b;
        }
    }
    if (url.isLocalFile()) {
        QFile f(url.toLocalFile());
        if (f.open(QIODevice::ReadOnly)) {
            return f.readAll();
        }
    }
    return {};
}

int componentCount(const QString& type)
{
    if (type == QLatin1String("SCALAR")) return 1;
    if (type == QLatin1String("VEC2")) return 2;
    if (type == QLatin1String("VEC3")) return 3;
    if (type == QLatin1String("VEC4")) return 4;
    if (type == QLatin1String("MAT2")) return 4;
    if (type == QLatin1String("MAT3")) return 9;
    if (type == QLatin1String("MAT4")) return 16;
    return 0;
}

int componentSize(int componentType)
{
    switch (componentType) {
    case 5120: return 1; // BYTE
    case 5121: return 1; // UNSIGNED_BYTE
    case 5122: return 2; // SHORT
    case 5123: return 2; // UNSIGNED_SHORT
    case 5125: return 4; // UNSIGNED_INT
    case 5126: return 4; // FLOAT
    default: return 0;
    }
}

float readComponent(const QByteArray& data, int off, int componentType, bool normalized, bool* ok)
{
    switch (componentType) {
    case 5120: {
        if (off < 0 || off + 1 > data.size()) { if (ok) *ok = false; return 0.f; }
        const auto v = static_cast<signed char>(data.at(off));
        if (ok) *ok = true;
        return normalized ? std::max(-1.f, v / 127.f) : static_cast<float>(v);
    }
    case 5121: {
        if (off < 0 || off + 1 > data.size()) { if (ok) *ok = false; return 0.f; }
        const auto v = static_cast<unsigned char>(data.at(off));
        if (ok) *ok = true;
        return normalized ? v / 255.f : static_cast<float>(v);
    }
    case 5122: {
        if (off < 0 || off + 2 > data.size()) { if (ok) *ok = false; return 0.f; }
        qint16 v = 0;
        std::memcpy(&v, data.constData() + off, 2);
        if (ok) *ok = true;
        return normalized ? std::max(-1.f, v / 32767.f) : static_cast<float>(v);
    }
    case 5123: {
        if (off < 0 || off + 2 > data.size()) { if (ok) *ok = false; return 0.f; }
        quint16 v = 0;
        std::memcpy(&v, data.constData() + off, 2);
        if (ok) *ok = true;
        return normalized ? v / 65535.f : static_cast<float>(v);
    }
    case 5125: {
        const quint32 v = u32At(data, off, ok);
        return static_cast<float>(v);
    }
    case 5126: {
        return f32At(data, off, ok);
    }
    default:
        if (ok) *ok = false;
        return 0.f;
    }
}

struct GltfBuffers {
    QJsonObject root;
    QVector<QByteArray> buffers;
    QVector<QImage> images;
    QVector<int> textureImages;
    QVector<Tile3DMaterial> materials;
    QUrl baseUrl;
    GltfLoadOptions options;
    QStringList unsupportedUsed;
};

bool readAccessorFloats(const GltfBuffers& g, int accessorIndex, int wantComponents,
                        std::vector<float>& out, int* outComponents, QString* error)
{
    const QJsonArray accessors = g.root.value(QStringLiteral("accessors")).toArray();
    if (accessorIndex < 0 || accessorIndex >= accessors.size()) {
        if (error) *error = QStringLiteral("glTF accessor index out of range");
        return false;
    }
    const QJsonObject acc = accessors.at(accessorIndex).toObject();
    const int bufferViewIndex = acc.value(QStringLiteral("bufferView")).toInt(-1);
    if (bufferViewIndex < 0) {
        if (error) *error = QStringLiteral("glTF accessor has no bufferView");
        return false;
    }
    const QJsonArray views = g.root.value(QStringLiteral("bufferViews")).toArray();
    if (bufferViewIndex >= views.size()) {
        if (error) *error = QStringLiteral("glTF bufferView index out of range");
        return false;
    }
    const QJsonObject bv = views.at(bufferViewIndex).toObject();
    const int bufferIndex = bv.value(QStringLiteral("buffer")).toInt(0);
    if (bufferIndex < 0 || bufferIndex >= g.buffers.size()) {
        if (error) *error = QStringLiteral("glTF buffer index out of range");
        return false;
    }
    const QByteArray& buf = g.buffers.at(bufferIndex);
    const int comps = componentCount(acc.value(QStringLiteral("type")).toString());
    const int compType = acc.value(QStringLiteral("componentType")).toInt(0);
    const int compSize = componentSize(compType);
    const int count = acc.value(QStringLiteral("count")).toInt(0);
    const bool normalized = acc.value(QStringLiteral("normalized")).toBool(false);
    if (comps <= 0 || compSize <= 0 || count < 0) {
        if (error) *error = QStringLiteral("glTF accessor has invalid type/componentType/count");
        return false;
    }
    if (wantComponents > 0 && wantComponents > comps) {
        if (error) *error = QStringLiteral("glTF accessor component count mismatch");
        return false;
    }
    const int viewOffset = bv.value(QStringLiteral("byteOffset")).toInt(0);
    const int accOffset = acc.value(QStringLiteral("byteOffset")).toInt(0);
    const int viewStride = bv.value(QStringLiteral("byteStride")).toInt(0);
    const int elemSize = comps * compSize;
    const int stride = (viewStride > 0) ? viewStride : elemSize;
    const qint64 need = static_cast<qint64>(viewOffset) + accOffset
        + static_cast<qint64>(count > 0 ? count - 1 : 0) * stride + elemSize;
    if (need > buf.size()) {
        if (error) *error = QStringLiteral("glTF accessor data exceeds buffer size");
        return false;
    }
    const int useComps = wantComponents > 0 ? wantComponents : comps;
    out.resize(static_cast<size_t>(count) * static_cast<size_t>(useComps));
    for (int i = 0; i < count; ++i) {
        const int base = viewOffset + accOffset + i * stride;
        for (int c = 0; c < useComps; ++c) {
            bool ok = false;
            const float v = readComponent(buf, base + c * compSize, compType, normalized, &ok);
            if (!ok) {
                if (error) *error = QStringLiteral("glTF accessor read out of bounds");
                return false;
            }
            out[static_cast<size_t>(i) * useComps + c] = v;
        }
    }
    if (outComponents) *outComponents = useComps;
    return true;
}

bool readAccessorIndices(const GltfBuffers& g, int accessorIndex,
                         std::vector<uint32_t>& out, QString* error)
{
    const QJsonArray accessors = g.root.value(QStringLiteral("accessors")).toArray();
    if (accessorIndex < 0 || accessorIndex >= accessors.size()) {
        if (error) *error = QStringLiteral("glTF index accessor out of range");
        return false;
    }
    const QJsonObject acc = accessors.at(accessorIndex).toObject();
    const int bufferViewIndex = acc.value(QStringLiteral("bufferView")).toInt(-1);
    const QJsonArray views = g.root.value(QStringLiteral("bufferViews")).toArray();
    if (bufferViewIndex < 0 || bufferViewIndex >= views.size()) {
        if (error) *error = QStringLiteral("glTF index bufferView invalid");
        return false;
    }
    const QJsonObject bv = views.at(bufferViewIndex).toObject();
    const int bufferIndex = bv.value(QStringLiteral("buffer")).toInt(0);
    if (bufferIndex < 0 || bufferIndex >= g.buffers.size()) {
        if (error) *error = QStringLiteral("glTF index buffer invalid");
        return false;
    }
    const QByteArray& buf = g.buffers.at(bufferIndex);
    const int compType = acc.value(QStringLiteral("componentType")).toInt(5123);
    const int compSize = componentSize(compType);
    const int count = acc.value(QStringLiteral("count")).toInt(0);
    if (compSize <= 0 || count < 0) {
        if (error) *error = QStringLiteral("glTF index accessor invalid");
        return false;
    }
    const int base = bv.value(QStringLiteral("byteOffset")).toInt(0)
        + acc.value(QStringLiteral("byteOffset")).toInt(0);
    if (static_cast<qint64>(base) + static_cast<qint64>(count) * compSize > buf.size()) {
        if (error) *error = QStringLiteral("glTF index data exceeds buffer");
        return false;
    }
    out.resize(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        bool ok = false;
        const float v = readComponent(buf, base + i * compSize, compType, false, &ok);
        if (!ok) {
            if (error) *error = QStringLiteral("glTF index read failed");
            return false;
        }
        out[static_cast<size_t>(i)] = static_cast<uint32_t>(v);
    }
    return true;
}

Mat4d quatToMatrix(double x, double y, double z, double w, double sx, double sy, double sz,
                   double tx, double ty, double tz)
{
    const double len = std::sqrt(x * x + y * y + z * z + w * w);
    if (len > 1e-12) {
        x /= len; y /= len; z /= len; w /= len;
    } else {
        x = y = z = 0.0;
        w = 1.0;
    }
    const double r00 = 1.0 - 2.0 * (y * y + z * z);
    const double r01 = 2.0 * (x * y - z * w);
    const double r02 = 2.0 * (x * z + y * w);
    const double r10 = 2.0 * (x * y + z * w);
    const double r11 = 1.0 - 2.0 * (x * x + z * z);
    const double r12 = 2.0 * (y * z - x * w);
    const double r20 = 2.0 * (x * z - y * w);
    const double r21 = 2.0 * (y * z + x * w);
    const double r22 = 1.0 - 2.0 * (x * x + y * y);
    Mat4d out;
    out.m[0] = r00 * sx; out.m[1] = r10 * sx; out.m[2] = r20 * sx; out.m[3] = 0.0;
    out.m[4] = r01 * sy; out.m[5] = r11 * sy; out.m[6] = r21 * sy; out.m[7] = 0.0;
    out.m[8] = r02 * sz; out.m[9] = r12 * sz; out.m[10] = r22 * sz; out.m[11] = 0.0;
    out.m[12] = tx; out.m[13] = ty; out.m[14] = tz; out.m[15] = 1.0;
    return out;
}

Mat4d nodeLocalMatrix(const QJsonObject& node)
{
    if (node.contains(QStringLiteral("matrix"))) {
        const QJsonArray a = node.value(QStringLiteral("matrix")).toArray();
        if (a.size() == 16) {
            double m[16];
            for (int i = 0; i < 16; ++i) m[i] = a.at(i).toDouble();
            return Mat4d::fromColumnMajor(m);
        }
    }
    const QJsonArray t = node.value(QStringLiteral("translation")).toArray();
    const QJsonArray r = node.value(QStringLiteral("rotation")).toArray();
    const QJsonArray s = node.value(QStringLiteral("scale")).toArray();
    const double tx = t.size() >= 3 ? t.at(0).toDouble() : 0.0;
    const double ty = t.size() >= 3 ? t.at(1).toDouble() : 0.0;
    const double tz = t.size() >= 3 ? t.at(2).toDouble() : 0.0;
    const double rx = r.size() >= 4 ? r.at(0).toDouble() : 0.0;
    const double ry = r.size() >= 4 ? r.at(1).toDouble() : 0.0;
    const double rz = r.size() >= 4 ? r.at(2).toDouble() : 0.0;
    const double rw = r.size() >= 4 ? r.at(3).toDouble() : 1.0;
    const double sx = s.size() >= 3 ? s.at(0).toDouble() : 1.0;
    const double sy = s.size() >= 3 ? s.at(1).toDouble() : 1.0;
    const double sz = s.size() >= 3 ? s.at(2).toDouble() : 1.0;
    return quatToMatrix(rx, ry, rz, rw, sx, sy, sz, tx, ty, tz);
}

void finalizePrimitiveBounds(Tile3DMeshPrimitive& prim)
{
    prim.bounds = {};
    for (const Tile3DVertex& v : prim.vertices) {
        prim.bounds.expand(QVector3D(v.px, v.py, v.pz));
    }
}

Tile3DMaterial defaultMaterial()
{
    return Tile3DMaterial{};
}

} // namespace

Mat4d gltfYUpToZUp()
{
    // Rx(+90°): (x, y, z) -> (x, -z, y), column-major.
    Mat4d r;
    r.m[0] = 1; r.m[1] = 0; r.m[2] = 0; r.m[3] = 0;
    r.m[4] = 0; r.m[5] = 0; r.m[6] = 1; r.m[7] = 0;
    r.m[8] = 0; r.m[9] = -1; r.m[10] = 0; r.m[11] = 0;
    r.m[12] = 0; r.m[13] = 0; r.m[14] = 0; r.m[15] = 1;
    return r;
}

#ifdef MLQT_HAVE_DRACO
bool dracoAttributeToFloats(const draco::PointAttribute* attr, int pointCount,
                            int wantComponents, std::vector<float>& out)
{
    if (!attr || pointCount <= 0 || wantComponents <= 0) {
        return false;
    }
    const int comps = attr->num_components();
    if (comps <= 0) {
        return false;
    }
    out.assign(static_cast<size_t>(pointCount) * wantComponents, 0.f);
    std::vector<float> tmp(static_cast<size_t>(comps), 0.f);
    for (int i = 0; i < pointCount; ++i) {
        const draco::AttributeValueIndex avi = attr->mapped_index(draco::PointIndex(i));
        if (!attr->ConvertValue(avi, static_cast<int8_t>(comps), tmp.data())) {
            return false;
        }
        for (int c = 0; c < wantComponents; ++c) {
            out[static_cast<size_t>(i) * wantComponents + c] =
                c < comps ? tmp[static_cast<size_t>(c)] : 0.f;
        }
    }
    return true;
}

bool decodeDracoPrimitive(const QByteArray& compressed, const QJsonObject& dracoAttrs,
                          std::vector<float>& pos, int& vcount,
                          std::vector<float>& normals, bool& hasNormals,
                          std::vector<float>& uvs, bool& hasUv,
                          std::vector<float>& colors, int& colorComps, bool& hasColors,
                          std::vector<uint32_t>& indices, QString* error)
{
    hasNormals = false;
    hasUv = false;
    hasColors = false;
    colorComps = 0;
    vcount = 0;
    if (compressed.isEmpty()) {
        if (error) *error = QStringLiteral("empty Draco bufferView");
        return false;
    }
    draco::DecoderBuffer buffer;
    buffer.Init(compressed.constData(), compressed.size());
    draco::Decoder decoder;
    auto decoded = decoder.DecodeMeshFromBuffer(&buffer);
    if (!decoded.ok()) {
        if (error) *error = QStringLiteral("Draco decode failed: %1")
                                .arg(QString::fromStdString(decoded.status().error_msg_string()));
        return false;
    }
    std::unique_ptr<draco::Mesh> mesh = std::move(decoded).value();
    if (!mesh || mesh->num_points() <= 0) {
        if (error) *error = QStringLiteral("Draco mesh is empty");
        return false;
    }
    const int pointCount = static_cast<int>(mesh->num_points());
    auto attrFor = [&](const char* name) -> const draco::PointAttribute* {
        const QJsonValue v = dracoAttrs.value(QLatin1String(name));
        if (!v.isDouble()) {
            return nullptr;
        }
        const int uid = v.toInt(-1);
        if (uid < 0) {
            return nullptr;
        }
        return mesh->GetAttributeByUniqueId(static_cast<uint32_t>(uid));
    };
    const draco::PointAttribute* posAttr = attrFor("POSITION");
    if (!posAttr || !dracoAttributeToFloats(posAttr, pointCount, 3, pos)) {
        if (error) *error = QStringLiteral("Draco primitive missing POSITION attribute");
        return false;
    }
    vcount = pointCount;
    if (const draco::PointAttribute* a = attrFor("NORMAL")) {
        hasNormals = dracoAttributeToFloats(a, pointCount, 3, normals);
    }
    if (const draco::PointAttribute* a = attrFor("TEXCOORD_0")) {
        hasUv = dracoAttributeToFloats(a, pointCount, 2, uvs);
    }
    if (const draco::PointAttribute* a = attrFor("COLOR_0")) {
        colorComps = std::clamp<int>(a->num_components(), 1, 4);
        hasColors = dracoAttributeToFloats(a, pointCount, colorComps, colors);
    }
    const uint32_t faceCount = mesh->num_faces();
    indices.clear();
    indices.reserve(static_cast<size_t>(faceCount) * 3);
    for (uint32_t f = 0; f < faceCount; ++f) {
        const draco::Mesh::Face& face = mesh->face(draco::FaceIndex(f));
        for (int c = 0; c < 3; ++c) {
            const uint32_t pi = face[c].value();
            if (pi >= static_cast<uint32_t>(pointCount)) {
                if (error) *error = QStringLiteral("Draco face references invalid point");
                return false;
            }
            indices.push_back(pi);
        }
    }
    return !indices.empty();
}
#endif

bool parseGltfJson(const QByteArray& json,
                   const QByteArray& bin,
                   const QUrl& baseUrl,
                   QSharedPointer<Tile3DContent>& out,
                   QString* error,
                   const GltfLoadOptions& options)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("invalid glTF JSON: %1").arg(pe.errorString());
        return false;
    }
    GltfBuffers g;
    g.root = doc.object();
    g.baseUrl = baseUrl;
    g.options = options;

    const QJsonObject asset = g.root.value(QStringLiteral("asset")).toObject();
    const QString version = asset.value(QStringLiteral("version")).toString();
    if (version != QLatin1String("2.0")) {
        if (error) *error = QStringLiteral("unsupported glTF version '%1'").arg(version);
        return false;
    }

    const QJsonArray req = g.root.value(QStringLiteral("extensionsRequired")).toArray();
    QStringList supported = {QStringLiteral("CESIUM_RTC"),
                             QStringLiteral("KHR_materials_unlit"),
                             QStringLiteral("KHR_texture_transform")};
#ifdef MLQT_HAVE_DRACO
    supported.push_back(QStringLiteral("KHR_draco_mesh_compression"));
#endif
    for (const QJsonValue& v : req) {
        const QString name = v.toString();
        if (!supported.contains(name)) {
            if (error) {
                if (name == QLatin1String("KHR_draco_mesh_compression")) {
                    *error = QStringLiteral(
                        "KHR_draco_mesh_compression is not supported (Draco library not enabled at build time)");
                } else {
                    *error = QStringLiteral("unsupported required glTF extension: %1").arg(name);
                }
            }
            return false;
        }
    }
    const QJsonArray used = g.root.value(QStringLiteral("extensionsUsed")).toArray();
    for (const QJsonValue& v : used) {
        const QString name = v.toString();
        if (!supported.contains(name)) {
            g.unsupportedUsed.push_back(name);
        }
    }

    // Buffers
    const QJsonArray buffers = g.root.value(QStringLiteral("buffers")).toArray();
    const QJsonArray images = g.root.value(QStringLiteral("images")).toArray();

    // Batch-prefetch external buffers/images concurrently (remote textures dominate load time).
    QHash<QString, QByteArray> prefetched;
    if (options.resolveResources) {
        QVector<QUrl> urls;
        auto collect = [&](const QString& uri) {
            if (uri.isEmpty() || uri.startsWith(QLatin1String("data:"), Qt::CaseInsensitive)) {
                return;
            }
            urls.push_back(baseUrl.resolved(QUrl(uri)));
        };
        for (const QJsonValue& bv : buffers) {
            collect(bv.toObject().value(QStringLiteral("uri")).toString());
        }
        for (const QJsonValue& iv : images) {
            collect(iv.toObject().value(QStringLiteral("uri")).toString());
        }
        if (!urls.isEmpty()) {
            prefetched = options.resolveResources(urls);
        }
    }
    if (!prefetched.isEmpty()) {
        const auto baseResolver = options.resolveResource;
        g.options.resolveResource = [prefetched, baseResolver](const QUrl& url) -> QByteArray {
            const auto it = prefetched.constFind(url.toString());
            if (it != prefetched.constEnd()) {
                return it.value();
            }
            return baseResolver ? baseResolver(url) : QByteArray();
        };
    }

    g.buffers.resize(buffers.size());
    for (int i = 0; i < buffers.size(); ++i) {
        const QJsonObject b = buffers.at(i).toObject();
        const QString uri = b.value(QStringLiteral("uri")).toString();
        QByteArray data;
        if (!uri.isEmpty()) {
            if (decodeDataUri(uri, data)) {
                // decoded
            } else {
                data = loadExternal(baseUrl.resolved(QUrl(uri)), g.options);
                if (data.isEmpty()) {
                    if (error) *error = QStringLiteral("failed to load glTF buffer: %1").arg(uri);
                    return false;
                }
            }
        } else if (i == 0) {
            data = bin;
        }
        g.buffers[i] = data;
    }

    // Images
    g.images.resize(images.size());
    const QJsonArray bufferViews = g.root.value(QStringLiteral("bufferViews")).toArray();
    for (int i = 0; i < images.size(); ++i) {
        const QJsonObject im = images.at(i).toObject();
        QByteArray bytes;
        const QString uri = im.value(QStringLiteral("uri")).toString();
        if (!uri.isEmpty()) {
            if (!decodeDataUri(uri, bytes)) {
                bytes = loadExternal(baseUrl.resolved(QUrl(uri)), g.options);
            }
        } else if (im.contains(QStringLiteral("bufferView"))) {
            const int vi = im.value(QStringLiteral("bufferView")).toInt(-1);
            if (vi >= 0 && vi < bufferViews.size()) {
                const QJsonObject bv = bufferViews.at(vi).toObject();
                const int bi = bv.value(QStringLiteral("buffer")).toInt(0);
                if (bi >= 0 && bi < g.buffers.size()) {
                    const int off = bv.value(QStringLiteral("byteOffset")).toInt(0);
                    const int len = bv.value(QStringLiteral("byteLength")).toInt(0);
                    if (off >= 0 && len > 0 && off + len <= g.buffers.at(bi).size()) {
                        bytes = g.buffers.at(bi).mid(off, len);
                    }
                }
            }
        }
        if (!bytes.isEmpty()) {
            QImage img;
            if (img.loadFromData(bytes)) {
                g.images[i] = img;
            }
        }
    }

    // Textures
    const QJsonArray textures = g.root.value(QStringLiteral("textures")).toArray();
    g.textureImages.resize(textures.size());
    for (int i = 0; i < textures.size(); ++i) {
        const QJsonObject t = textures.at(i).toObject();
        g.textureImages[i] = t.value(QStringLiteral("source")).toInt(-1);
    }

    // Materials
    const QJsonArray materials = g.root.value(QStringLiteral("materials")).toArray();
    g.materials.resize(materials.size());
    for (int i = 0; i < materials.size(); ++i) {
        const QJsonObject m = materials.at(i).toObject();
        Tile3DMaterial mat = defaultMaterial();
        const QJsonObject pbr = m.value(QStringLiteral("pbrMetallicRoughness")).toObject();
        const QJsonArray factor = pbr.value(QStringLiteral("baseColorFactor")).toArray();
        if (factor.size() >= 3) {
            mat.baseColorFactor = QVector3D(factor.at(0).toDouble(), factor.at(1).toDouble(),
                                            factor.at(2).toDouble());
        }
        if (factor.size() >= 4) {
            mat.alphaFactor = static_cast<float>(factor.at(3).toDouble());
        }
        if (pbr.contains(QStringLiteral("baseColorTexture"))) {
            const QJsonObject bt = pbr.value(QStringLiteral("baseColorTexture")).toObject();
            const int ti = bt.value(QStringLiteral("index")).toInt(-1);
            if (ti >= 0 && ti < g.textureImages.size()) {
                const int ii = g.textureImages.at(ti);
                if (ii >= 0 && ii < g.images.size() && !g.images.at(ii).isNull()) {
                    mat.hasTexture = true;
                    mat.baseColorTexture = g.images.at(ii);
                }
            }
            const QJsonObject ext = bt.value(QStringLiteral("extensions")).toObject();
            const QJsonObject tt = ext.value(QStringLiteral("KHR_texture_transform")).toObject();
            const QJsonArray off = tt.value(QStringLiteral("offset")).toArray();
            const QJsonArray sc = tt.value(QStringLiteral("scale")).toArray();
            if (off.size() >= 2) {
                mat.uvOffset[0] = static_cast<float>(off.at(0).toDouble());
                mat.uvOffset[1] = static_cast<float>(off.at(1).toDouble());
            }
            if (sc.size() >= 2) {
                mat.uvScale[0] = static_cast<float>(sc.at(0).toDouble());
                mat.uvScale[1] = static_cast<float>(sc.at(1).toDouble());
            }
        }
        const QString alphaMode = m.value(QStringLiteral("alphaMode")).toString();
        if (alphaMode == QLatin1String("MASK")) {
            mat.alphaMode = Tile3DAlphaMode::Mask;
        } else if (alphaMode == QLatin1String("BLEND")) {
            mat.alphaMode = Tile3DAlphaMode::Blend;
        }
        mat.alphaCutoff = static_cast<float>(m.value(QStringLiteral("alphaCutoff")).toDouble(0.5));
        mat.doubleSided = m.value(QStringLiteral("doubleSided")).toBool(false);
        const QJsonObject mext = m.value(QStringLiteral("extensions")).toObject();
        if (mext.contains(QStringLiteral("KHR_materials_unlit"))) {
            mat.unlit = true;
        }
        g.materials[i] = mat;
    }

    auto materialFor = [&](int index) -> Tile3DMaterial {
        if (index >= 0 && index < g.materials.size()) {
            return g.materials.at(index);
        }
        return defaultMaterial();
    };

    out = QSharedPointer<Tile3DContent>::create();
    out->kind = Tile3DContent::Kind::Mesh;
    out->contentToTile = options.gltfUpAxis.compare(QStringLiteral("Z"), Qt::CaseInsensitive) == 0
        ? Mat4d::identity() : gltfYUpToZUp();
    out->unsupportedExtensions = g.unsupportedUsed;

    // CESIUM_RTC extension
    const QJsonObject rootExt = g.root.value(QStringLiteral("extensions")).toObject();
    const QJsonObject rtcExt = rootExt.value(QStringLiteral("CESIUM_RTC")).toObject();
    const QJsonArray rtcCenter = rtcExt.value(QStringLiteral("center")).toArray();
    if (rtcCenter.size() >= 3) {
        const Mat4d t = Mat4d::translate(rtcCenter.at(0).toDouble(), rtcCenter.at(1).toDouble(),
                                         rtcCenter.at(2).toDouble());
        out->contentToTile = t * out->contentToTile;
    }

    const QJsonArray meshes = g.root.value(QStringLiteral("meshes")).toArray();
    const QJsonArray nodes = g.root.value(QStringLiteral("nodes")).toArray();
    const QJsonArray scenes = g.root.value(QStringLiteral("scenes")).toArray();

    auto processMesh = [&](int meshIndex, const Mat4d& world) -> bool {
        if (meshIndex < 0 || meshIndex >= meshes.size()) {
            return true;
        }
        const QJsonArray prims = meshes.at(meshIndex).toObject()
                                     .value(QStringLiteral("primitives")).toArray();
        Mat4d invWorld = world.inverse();
        for (const QJsonValue& pv : prims) {
            const QJsonObject prim = pv.toObject();
            const QJsonObject primExt = prim.value(QStringLiteral("extensions")).toObject();
            const QJsonObject dracoExt =
                primExt.value(QStringLiteral("KHR_draco_mesh_compression")).toObject();
            std::vector<float> pos;
            std::vector<float> normals;
            std::vector<float> uvs;
            std::vector<float> colors;
            int colorComps = 0;
            bool hasNormals = false;
            bool hasUv = false;
            bool hasColors = false;
            std::vector<uint32_t> indices;
            int vcount = 0;

            if (!dracoExt.isEmpty()) {
#ifdef MLQT_HAVE_DRACO
                const int bvIdx = dracoExt.value(QStringLiteral("bufferView")).toInt(-1);
                if (bvIdx < 0 || bvIdx >= bufferViews.size()) {
                    if (error) *error = QStringLiteral("Draco bufferView index out of range");
                    return false;
                }
                const QJsonObject bv = bufferViews.at(bvIdx).toObject();
                const int bi = bv.value(QStringLiteral("buffer")).toInt(0);
                const int off = bv.value(QStringLiteral("byteOffset")).toInt(0);
                const int len = bv.value(QStringLiteral("byteLength")).toInt(0);
                if (bi < 0 || bi >= g.buffers.size() || off < 0 || len <= 0
                    || off + len > g.buffers.at(bi).size()) {
                    if (error) *error = QStringLiteral("Draco bufferView out of bounds");
                    return false;
                }
                const QByteArray compressed = g.buffers.at(bi).mid(off, len);
                const QJsonObject dracoAttrs =
                    dracoExt.value(QStringLiteral("attributes")).toObject();
                if (!decodeDracoPrimitive(compressed, dracoAttrs, pos, vcount, normals,
                                          hasNormals, uvs, hasUv, colors, colorComps,
                                          hasColors, indices, error)) {
                    if (error && error->isEmpty()) {
                        *error = QStringLiteral("failed to decode Draco primitive");
                    }
                    return false;
                }
#else
                if (error) {
                    *error = QStringLiteral(
                        "KHR_draco_mesh_compression requires Draco support (not enabled at build time)");
                }
                return false;
#endif
            } else {
                const QJsonObject attrs = prim.value(QStringLiteral("attributes")).toObject();
                if (!attrs.contains(QStringLiteral("POSITION"))) {
                    continue;
                }
                const int posIdx = attrs.value(QStringLiteral("POSITION")).toInt(-1);
                int comps = 0;
                if (!readAccessorFloats(g, posIdx, 3, pos, &comps, error)) {
                    return false;
                }
                vcount = static_cast<int>(pos.size() / 3);

                int ncomps = 0;
                hasNormals = attrs.contains(QStringLiteral("NORMAL"))
                    && readAccessorFloats(g, attrs.value(QStringLiteral("NORMAL")).toInt(-1), 3,
                                          normals, &ncomps, error);
                int uvcomps = 0;
                hasUv = attrs.contains(QStringLiteral("TEXCOORD_0"))
                    && readAccessorFloats(g, attrs.value(QStringLiteral("TEXCOORD_0")).toInt(-1),
                                          2, uvs, &uvcomps, error);
                if (attrs.contains(QStringLiteral("COLOR_0"))) {
                    hasColors = readAccessorFloats(
                        g, attrs.value(QStringLiteral("COLOR_0")).toInt(-1), 0, colors,
                        &colorComps, error);
                    if (!hasColors) {
                        return false;
                    }
                }

                const bool hasIndices = prim.contains(QStringLiteral("indices"));
                if (hasIndices) {
                    if (!readAccessorIndices(g, prim.value(QStringLiteral("indices")).toInt(-1),
                                             indices, error)) {
                        return false;
                    }
                } else {
                    indices.resize(static_cast<size_t>(vcount));
                    for (int i = 0; i < vcount; ++i) {
                        indices[static_cast<size_t>(i)] = static_cast<uint32_t>(i);
                    }
                }
            }

            // Convert primitive mode (4 triangles, 5 strip, 6 fan).
            const int mode = prim.value(QStringLiteral("mode")).toInt(4);
            std::vector<uint32_t> tris;
            if (mode == 4) {
                tris = std::move(indices);
            } else if (mode == 5 || mode == 6) {
                if (indices.size() >= 3) {
                    tris.reserve((indices.size() - 2) * 3);
                    for (size_t i = 0; i + 2 < indices.size(); ++i) {
                        uint32_t a = 0, b = 0, c = 0;
                        if (mode == 5) {
                            a = indices[i];
                            b = indices[i + 1];
                            c = indices[i + 2];
                            if (i % 2 == 1) {
                                std::swap(b, c);
                            }
                        } else {
                            a = indices[0];
                            b = indices[i + 1];
                            c = indices[i + 2];
                        }
                        tris.push_back(a);
                        tris.push_back(b);
                        tris.push_back(c);
                    }
                }
            } else {
                // Non-triangle primitives are skipped.
                continue;
            }
            if (tris.size() % 3 != 0) {
                tris.resize(tris.size() - (tris.size() % 3));
            }
            if (tris.empty()) {
                continue;
            }

            Tile3DMeshPrimitive outPrim;
            outPrim.material = materialFor(prim.value(QStringLiteral("material")).toInt(-1));
            outPrim.vertices.resize(static_cast<size_t>(vcount));
            for (int i = 0; i < vcount; ++i) {
                Tile3DVertex v;
                const Vec3d p{pos[static_cast<size_t>(i) * 3 + 0],
                              pos[static_cast<size_t>(i) * 3 + 1],
                              pos[static_cast<size_t>(i) * 3 + 2]};
                const Vec3d w = world.transformPoint(p);
                v.px = static_cast<float>(w.x);
                v.py = static_cast<float>(w.y);
                v.pz = static_cast<float>(w.z);

                if (hasNormals && normals.size() >= static_cast<size_t>(vcount) * 3) {
                    const double nx = normals[static_cast<size_t>(i) * 3 + 0];
                    const double ny = normals[static_cast<size_t>(i) * 3 + 1];
                    const double nz = normals[static_cast<size_t>(i) * 3 + 2];
                    // inverse-transpose: inv.m[row*4 + col] as derived.
                    double tx = invWorld.m[0] * nx + invWorld.m[1] * ny + invWorld.m[2] * nz;
                    double ty = invWorld.m[4] * nx + invWorld.m[5] * ny + invWorld.m[6] * nz;
                    double tz = invWorld.m[8] * nx + invWorld.m[9] * ny + invWorld.m[10] * nz;
                    const double len = std::sqrt(tx * tx + ty * ty + tz * tz);
                    if (len > 1e-12) {
                        tx /= len; ty /= len; tz /= len;
                    } else {
                        tx = 0; ty = 1; tz = 0;
                    }
                    v.nx = static_cast<float>(tx);
                    v.ny = static_cast<float>(ty);
                    v.nz = static_cast<float>(tz);
                }
                if (hasUv && uvs.size() >= static_cast<size_t>(vcount) * 2) {
                    v.u = uvs[static_cast<size_t>(i) * 2 + 0];
                    v.v = uvs[static_cast<size_t>(i) * 2 + 1];
                }
                if (hasColors && colorComps > 0 && colors.size() >= static_cast<size_t>(vcount) * colorComps) {
                    const float r = colors[static_cast<size_t>(i) * colorComps + 0];
                    const float gg = colors[static_cast<size_t>(i) * colorComps + (colorComps > 1 ? 1 : 0)];
                    const float b = colors[static_cast<size_t>(i) * colorComps + (colorComps > 2 ? 2 : 0)];
                    const float a = colors[static_cast<size_t>(i) * colorComps + (colorComps > 3 ? 3 : 0)];
                    auto toByte = [](float c) -> unsigned char {
                        if (c <= 1.0f && c >= 0.0f) {
                            return static_cast<unsigned char>(std::lround(c * 255.0f));
                        }
                        return static_cast<unsigned char>(std::clamp(c, 0.0f, 255.0f));
                    };
                    v.r = toByte(r);
                    v.g = toByte(gg);
                    v.b = toByte(b);
                    v.a = colorComps > 3 ? toByte(a) : 255;
                }
                outPrim.vertices[static_cast<size_t>(i)] = v;
            }
            outPrim.indices = std::move(tris);
            finalizePrimitiveBounds(outPrim);
            out->primitives.push_back(std::move(outPrim));
        }
        return true;
    };

    // Traverse scenes/nodes.
    QVector<int> roots;
    if (!scenes.isEmpty()) {
        int sceneIndex = g.root.value(QStringLiteral("scene")).toInt(0);
        if (sceneIndex < 0 || sceneIndex >= scenes.size()) sceneIndex = 0;
        const QJsonArray rn = scenes.at(sceneIndex).toObject()
                                  .value(QStringLiteral("nodes")).toArray();
        for (const QJsonValue& v : rn) roots.push_back(v.toInt(-1));
    } else if (!nodes.isEmpty()) {
        QSet<int> childSet;
        for (const QJsonValue& nv : nodes) {
            const QJsonArray ch = nv.toObject().value(QStringLiteral("children")).toArray();
            for (const QJsonValue& cv : ch) childSet.insert(cv.toInt(-1));
        }
        for (int i = 0; i < nodes.size(); ++i) {
            if (!childSet.contains(i)) roots.push_back(i);
        }
    }

    std::function<bool(int, const Mat4d&, int)> visit = [&](int nodeIndex, const Mat4d& parent,
                                                            int depth) -> bool {
        if (nodeIndex < 0 || nodeIndex >= nodes.size() || depth > 64) {
            return true;
        }
        const QJsonObject node = nodes.at(nodeIndex).toObject();
        const Mat4d world = parent * nodeLocalMatrix(node);
        if (node.contains(QStringLiteral("mesh"))) {
            if (!processMesh(node.value(QStringLiteral("mesh")).toInt(-1), world)) {
                return false;
            }
        }
        const QJsonArray ch = node.value(QStringLiteral("children")).toArray();
        for (const QJsonValue& cv : ch) {
            if (!visit(cv.toInt(-1), world, depth + 1)) {
                return false;
            }
        }
        return true;
    };

    for (int r : roots) {
        if (!visit(r, Mat4d::identity(), 0)) {
            return false;
        }
    }

    if (out->primitives.empty()) {
        // A valid glTF may be empty; keep content but report no geometry.
    }
    return true;
}

bool parseGlb(const QByteArray& glb,
              const QUrl& baseUrl,
              QSharedPointer<Tile3DContent>& out,
              QString* error,
              const GltfLoadOptions& options)
{
    if (glb.size() < 20) {
        if (error) *error = QStringLiteral("GLB too short");
        return false;
    }
    if (glb.left(4) != QByteArray("glTF")) {
        if (error) *error = QStringLiteral("invalid GLB magic");
        return false;
    }
    bool ok = false;
    const quint32 version = u32At(glb, 4, &ok);
    const quint32 length = u32At(glb, 8, &ok);
    if (!ok || version != 2) {
        if (error) *error = QStringLiteral("unsupported GLB version");
        return false;
    }
    if (length > static_cast<quint32>(glb.size())) {
        if (error) *error = QStringLiteral("GLB length exceeds data size");
        return false;
    }
    QByteArray jsonChunk;
    QByteArray binChunk;
    int off = 12;
    while (off + 8 <= static_cast<int>(length)) {
        bool okLen = false;
        const quint32 chunkLen = u32At(glb, off, &okLen);
        const quint32 chunkType = u32At(glb, off + 4, &okLen);
        if (!okLen || off + 8 + static_cast<int>(chunkLen) > glb.size()) {
            if (error) *error = QStringLiteral("GLB chunk out of bounds");
            return false;
        }
        const QByteArray chunk = glb.mid(off + 8, static_cast<int>(chunkLen));
        if (chunkType == 0x4E4F534Au) { // JSON
            jsonChunk = chunk;
        } else if (chunkType == 0x004E4942u) { // BIN
            if (binChunk.isEmpty()) binChunk = chunk;
        }
        off += 8 + static_cast<int>(chunkLen);
        off = (off + 3) & ~3;
    }
    if (jsonChunk.isEmpty()) {
        if (error) *error = QStringLiteral("GLB missing JSON chunk");
        return false;
    }
    return parseGltfJson(jsonChunk, binChunk, baseUrl, out, error, options);
}

} // namespace source
} // namespace maplite
