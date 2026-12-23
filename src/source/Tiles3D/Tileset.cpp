#include "maplite/source/Tiles3D/Tileset.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <functional>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace source {
namespace {

constexpr double kRad2Deg = 180.0 / 3.14159265358979323846;
constexpr int kMaxTileDepth = 64;
constexpr int kMaxTileNodes = 500000;

QString resolveUri(const QUrl& baseUrl, const QString& uri)
{
    const QUrl u(uri);
    if (!u.isRelative()) {
        return u.toString();
    }
    return baseUrl.resolved(u).toString();
}

bool parseBoundingVolume(const QJsonObject& obj, BoundingVolume& out, QString* error)
{
    if (obj.contains(QStringLiteral("box"))) {
        const QJsonArray a = obj.value(QStringLiteral("box")).toArray();
        if (a.size() != 12) {
            if (error) *error = QStringLiteral("boundingVolume.box must have 12 numbers");
            return false;
        }
        out.kind = BoundingVolume::Kind::Box;
        for (int i = 0; i < 12; ++i) out.box[i] = a.at(i).toDouble();
        return true;
    }
    if (obj.contains(QStringLiteral("sphere"))) {
        const QJsonArray a = obj.value(QStringLiteral("sphere")).toArray();
        if (a.size() != 4) {
            if (error) *error = QStringLiteral("boundingVolume.sphere must have 4 numbers");
            return false;
        }
        out.kind = BoundingVolume::Kind::Sphere;
        for (int i = 0; i < 4; ++i) out.sphere[i] = a.at(i).toDouble();
        return true;
    }
    if (obj.contains(QStringLiteral("region"))) {
        const QJsonArray a = obj.value(QStringLiteral("region")).toArray();
        if (a.size() != 6) {
            if (error) *error = QStringLiteral("boundingVolume.region must have 6 numbers");
            return false;
        }
        out.kind = BoundingVolume::Kind::Region;
        for (int i = 0; i < 6; ++i) out.region[i] = a.at(i).toDouble();
        return true;
    }
    if (error) *error = QStringLiteral("boundingVolume has no box/sphere/region");
    return false;
}

bool parseTransform(const QJsonObject& obj, Mat4d& out, QString* error)
{
    if (!obj.contains(QStringLiteral("transform"))) {
        out = Mat4d::identity();
        return true;
    }
    const QJsonArray a = obj.value(QStringLiteral("transform")).toArray();
    if (a.size() != 16) {
        if (error) *error = QStringLiteral("tile.transform must have 16 numbers");
        return false;
    }
    double m[16];
    for (int i = 0; i < 16; ++i) m[i] = a.at(i).toDouble();
    out = Mat4d::fromColumnMajor(m);
    return true;
}

QSharedPointer<Tile3DNode> parseTileNode(const QJsonObject& obj,
                                         const QUrl& baseUrl,
                                         const Mat4d& parentWorld,
                                         const QString& id,
                                         int depth,
                                         int& nodeCount,
                                         QString* error)
{
    if (depth > kMaxTileDepth) {
        if (error) *error = QStringLiteral("tileset tree exceeds max depth");
        return nullptr;
    }
    if (++nodeCount > kMaxTileNodes) {
        if (error) *error = QStringLiteral("tileset tree exceeds max node count");
        return nullptr;
    }

    auto node = QSharedPointer<Tile3DNode>::create();
    node->id = id;
    node->depth = depth;

    const QJsonObject bvObj = obj.value(QStringLiteral("boundingVolume")).toObject();
    if (!parseBoundingVolume(bvObj, node->boundingVolume, error)) {
        return nullptr;
    }

    node->geometricError = obj.value(QStringLiteral("geometricError")).toDouble(0.0);
    const QString refine = obj.value(QStringLiteral("refine")).toString();
    node->refineAdd = (refine.compare(QStringLiteral("ADD"), Qt::CaseInsensitive) == 0);

    Mat4d local;
    if (!parseTransform(obj, local, error)) {
        return nullptr;
    }
    node->localTransform = local;
    node->worldEcef = parentWorld * local;

    auto addContent = [&](const QJsonObject& c) -> bool {
        QString uri = c.value(QStringLiteral("uri")).toString();
        if (uri.isEmpty()) {
            uri = c.value(QStringLiteral("url")).toString(); // legacy 1.0
        }
        if (uri.isEmpty()) {
            if (error) *error = QStringLiteral("tile content missing uri");
            return false;
        }
        auto ref = QSharedPointer<TileContentRef>::create();
        ref->uri = uri;
        ref->resolvedUrl = resolveUri(baseUrl, uri);
        ref->tileId = node->id;
        node->contents.push_back(ref);
        if (!node->content) {
            node->content = ref;
        }
        return true;
    };

    if (obj.contains(QStringLiteral("content"))) {
        const QJsonObject c = obj.value(QStringLiteral("content")).toObject();
        if (!addContent(c)) {
            return nullptr;
        }
    }
    if (obj.contains(QStringLiteral("contents"))) {
        const QJsonArray arr = obj.value(QStringLiteral("contents")).toArray();
        for (const QJsonValue& v : arr) {
            if (!addContent(v.toObject())) {
                return nullptr;
            }
        }
    }

    if (node->content) {
        const QString path = node->content->resolvedUrl;
        const int queryPos = path.indexOf(QLatin1Char('?'));
        const QString clean = queryPos >= 0 ? path.left(queryPos) : path;
        node->contentIsExternalTileset = clean.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive);
    }

    const QJsonArray children = obj.value(QStringLiteral("children")).toArray();
    for (int i = 0; i < children.size(); ++i) {
        const QString childId = id.isEmpty() ? QString::number(i)
                                             : (id + QLatin1Char('.') + QString::number(i));
        auto child = parseTileNode(children.at(i).toObject(), baseUrl, node->worldEcef,
                                   childId, depth + 1, nodeCount, error);
        if (!child) {
            return nullptr;
        }
        node->children.push_back(child);
    }
    return node;
}

void regionExtent(const double region[6], Extent& extent)
{
    const double west = region[0] * kRad2Deg;
    const double south = region[1] * kRad2Deg;
    const double east = region[2] * kRad2Deg;
    const double north = region[3] * kRad2Deg;
    extent = Extent(west, south, east, north);
}

} // namespace

bool Tileset::hasUnsupportedRequiredExtension(QString* outName) const
{
    static const QStringList kSupported = {
        QStringLiteral("CESIUM_RTC"),
        QStringLiteral("KHR_materials_unlit"),
        QStringLiteral("KHR_texture_transform"),
    };
    for (const QString& ext : extensionsRequired) {
        if (!kSupported.contains(ext)) {
            if (outName) *outName = ext;
            return true;
        }
    }
    return false;
}

QSharedPointer<Tileset> parseTilesetJson(const QByteArray& json,
                                         const QUrl& baseUrl,
                                         QString* error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) {
            *error = QStringLiteral("invalid tileset.json: %1").arg(pe.errorString());
        }
        return nullptr;
    }
    const QJsonObject rootObj = doc.object();
    const QJsonObject asset = rootObj.value(QStringLiteral("asset")).toObject();
    const QString version = asset.value(QStringLiteral("version")).toString();
    if (version.isEmpty()
        || (!version.startsWith(QLatin1String("1.")) && !version.startsWith(QLatin1String("0.")))) {
        if (error) {
            *error = QStringLiteral("unsupported 3D Tiles asset.version: '%1'").arg(version);
        }
        return nullptr;
    }
    if (!rootObj.contains(QStringLiteral("root"))
        || !rootObj.value(QStringLiteral("root")).isObject()) {
        if (error) *error = QStringLiteral("tileset.json missing root tile");
        return nullptr;
    }

    auto ts = QSharedPointer<Tileset>::create();
    ts->version = version;
    ts->baseUrl = baseUrl.toString();
    const QString upAxis = asset.value(QStringLiteral("gltfUpAxis")).toString();
    ts->gltfUpAxis = upAxis.compare(QStringLiteral("Z"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("Z") : QStringLiteral("Y");
    ts->geometricError = rootObj.value(QStringLiteral("geometricError")).toDouble(0.0);

    const QJsonArray used = rootObj.value(QStringLiteral("extensionsUsed")).toArray();
    for (const QJsonValue& v : used) ts->extensionsUsed.push_back(v.toString());
    const QJsonArray required = rootObj.value(QStringLiteral("extensionsRequired")).toArray();
    for (const QJsonValue& v : required) ts->extensionsRequired.push_back(v.toString());

    int nodeCount = 0;
    auto root = parseTileNode(rootObj.value(QStringLiteral("root")).toObject(), baseUrl,
                              Mat4d::identity(), QStringLiteral("0"), 0, nodeCount, error);
    if (!root) {
        return nullptr;
    }
    ts->root = root;
    ts->nodeCount = nodeCount;
    {
        std::function<void(const QSharedPointer<Tile3DNode>&)> indexNode =
            [&](const QSharedPointer<Tile3DNode>& n) {
                if (!n) return;
                n->gltfUpAxis = ts->gltfUpAxis;
                ts->nodeIndex.insert(n->id, n);
                for (const auto& child : n->children) indexNode(child);
            };
        indexNode(root);
    }

    // Estimate root extent (used for default anchor / fly-to).
    double lon = 0.0, lat = 0.0, h = 0.0;
    if (tilesetRootCenterWgs84(*ts, lon, lat, h)) {
        const double half = 0.001;
        ts->rootExtentWgs84 = Extent(lon - half, lat - half, lon + half, lat + half);
        if (root->boundingVolume.kind == BoundingVolume::Kind::Region) {
            Extent e;
            regionExtent(root->boundingVolume.region, e);
            ts->rootExtentWgs84 = e;
        }
    }
    return ts;
}

bool boundingVolumeToEcefAabb(const BoundingVolume& bv, const Mat4d& worldEcef,
                              Vec3d& outMin, Vec3d& outMax)
{
    auto reset = [&]() {
        outMin = {1e300, 1e300, 1e300};
        outMax = {-1e300, -1e300, -1e300};
    };
    auto expand = [&](const Vec3d& p) {
        outMin.x = std::min(outMin.x, p.x);
        outMin.y = std::min(outMin.y, p.y);
        outMin.z = std::min(outMin.z, p.z);
        outMax.x = std::max(outMax.x, p.x);
        outMax.y = std::max(outMax.y, p.y);
        outMax.z = std::max(outMax.z, p.z);
    };
    reset();

    switch (bv.kind) {
    case BoundingVolume::Kind::Box: {
        const Vec3d c{bv.box[0], bv.box[1], bv.box[2]};
        const Vec3d hx{bv.box[3], bv.box[4], bv.box[5]};
        const Vec3d hy{bv.box[6], bv.box[7], bv.box[8]};
        const Vec3d hz{bv.box[9], bv.box[10], bv.box[11]};
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sy = -1; sy <= 1; sy += 2) {
                for (int sz = -1; sz <= 1; sz += 2) {
                    const Vec3d local = c + hx * sx + hy * sy + hz * sz;
                    expand(worldEcef.transformPoint(local));
                }
            }
        }
        return true;
    }
    case BoundingVolume::Kind::Sphere: {
        const Vec3d c{bv.sphere[0], bv.sphere[1], bv.sphere[2]};
        const double r = bv.sphere[3];
        const Vec3d wc = worldEcef.transformPoint(c);
        // Approximate radius under scale/rotation.
        const Vec3d ex = worldEcef.transformVector({r, 0, 0});
        const Vec3d ey = worldEcef.transformVector({0, r, 0});
        const Vec3d ez = worldEcef.transformVector({0, 0, r});
        const double wr = std::max({ex.length(), ey.length(), ez.length()});
        outMin = {wc.x - wr, wc.y - wr, wc.z - wr};
        outMax = {wc.x + wr, wc.y + wr, wc.z + wr};
        return true;
    }
    case BoundingVolume::Kind::Region: {
        const double west = bv.region[0];
        const double south = bv.region[1];
        const double east = bv.region[2];
        const double north = bv.region[3];
        const double minH = bv.region[4];
        const double maxH = bv.region[5];
        constexpr int kSamples = 4;
        for (int iy = 0; iy <= kSamples; ++iy) {
            const double latRad = south + (north - south) * (static_cast<double>(iy) / kSamples);
            for (int ix = 0; ix <= kSamples; ++ix) {
                const double lonRad = west + (east - west) * (static_cast<double>(ix) / kSamples);
                for (double h : {minH, maxH}) {
                    expand(proj::ecefFromGeodetic(lonRad * kRad2Deg, latRad * kRad2Deg, h));
                }
            }
        }
        return true;
    }
    case BoundingVolume::Kind::None:
        break;
    }
    return false;
}

bool tilesetRootCenterWgs84(const Tileset& tileset, double& lonDeg, double& latDeg,
                            double& heightM)
{
    if (!tileset.root) {
        return false;
    }
    const BoundingVolume& bv = tileset.root->boundingVolume;
    if (bv.kind == BoundingVolume::Kind::Region) {
        lonDeg = (bv.region[0] + bv.region[2]) * 0.5 * kRad2Deg;
        latDeg = (bv.region[1] + bv.region[3]) * 0.5 * kRad2Deg;
        heightM = (bv.region[4] + bv.region[5]) * 0.5;
        return true;
    }
    Vec3d mn, mx;
    if (!boundingVolumeToEcefAabb(bv, tileset.root->worldEcef, mn, mx)) {
        return false;
    }
    const Vec3d center = (mn + mx) * 0.5;
    proj::geodeticFromEcef(center, lonDeg, latDeg, heightM);
    return true;
}

QSharedPointer<Tile3DNode> findTile3DNode(const QSharedPointer<Tile3DNode>& root,
                                          const QString& id)
{
    if (!root) {
        return nullptr;
    }
    if (root->id == id) {
        return root;
    }
    for (const auto& child : root->children) {
        if (auto found = findTile3DNode(child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace source
} // namespace maplite
