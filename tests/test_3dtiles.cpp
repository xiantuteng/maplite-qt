#include "maplite/core/Ecef.h"
#include "maplite/core/Mat4d.h"
#include "maplite/core/Projection.h"
#include "maplite/source/Tiles3D/Tile3DSource.h"
#include "maplite/source/Tiles3D/Tile3DTraversal.h"
#include "maplite/source/Tiles3D/TileContent.h"
#include "maplite/source/Tiles3D/Tileset.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <cmath>
#include <cstring>

using namespace maplite;
using namespace maplite::source;
using namespace maplite::proj;

namespace {

QByteArray buildGlb()
{
    // Simple Y-up quad (two triangles) with UVs, normals and a 2x2 PNG texture.
    const float positions[] = {
        0.f, 0.f, 0.f,
        10.f, 0.f, 0.f,
        10.f, 0.f, -10.f,
        0.f, 0.f, -10.f,
    };
    const float normals[] = {
        0.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f,
    };
    const float uvs[] = {
        0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f, 1.f,
    };
    const quint16 indices[] = {0, 1, 2, 0, 2, 3};

    QImage tex(2, 2, QImage::Format_RGBA8888);
    tex.fill(QColor(200, 40, 40, 255));
    QByteArray png;
    QBuffer pb(&png);
    pb.open(QIODevice::WriteOnly);
    tex.save(&pb, "PNG");
    pb.close();

    QByteArray bin;
    auto appendAligned = [&](const void* data, int size, int align) {
        while (bin.size() % align != 0) bin.append('\0');
        const int off = bin.size();
        bin.append(static_cast<const char*>(data), size);
        return off;
    };
    const int posOff = appendAligned(positions, sizeof(positions), 4);
    const int nrmOff = appendAligned(normals, sizeof(normals), 4);
    const int uvOff = appendAligned(uvs, sizeof(uvs), 4);
    const int idxOff = appendAligned(indices, sizeof(indices), 4);
    const int imgOff = appendAligned(png.constData(), png.size(), 4);

    QJsonObject root;
    QJsonObject asset;
    asset.insert(QStringLiteral("version"), QStringLiteral("2.0"));
    root.insert(QStringLiteral("asset"), asset);
    QJsonObject buffer;
    buffer.insert(QStringLiteral("byteLength"), bin.size());
    root.insert(QStringLiteral("buffers"), QJsonArray{buffer});

    auto makeView = [](int off, int len, int target) {
        QJsonObject v;
        v.insert(QStringLiteral("buffer"), 0);
        v.insert(QStringLiteral("byteOffset"), off);
        v.insert(QStringLiteral("byteLength"), len);
        if (target > 0) v.insert(QStringLiteral("target"), target);
        return v;
    };
    root.insert(QStringLiteral("bufferViews"),
                QJsonArray{makeView(posOff, sizeof(positions), 34962),
                           makeView(nrmOff, sizeof(normals), 34962),
                           makeView(uvOff, sizeof(uvs), 34962),
                           makeView(idxOff, sizeof(indices), 34963),
                           makeView(imgOff, png.size(), 0)});

    auto acc = [](int view, int compType, int count, const QString& type) {
        QJsonObject a;
        a.insert(QStringLiteral("bufferView"), view);
        a.insert(QStringLiteral("componentType"), compType);
        a.insert(QStringLiteral("count"), count);
        a.insert(QStringLiteral("type"), type);
        return a;
    };
    root.insert(QStringLiteral("accessors"),
                QJsonArray{acc(0, 5126, 4, QStringLiteral("VEC3")),
                           acc(1, 5126, 4, QStringLiteral("VEC3")),
                           acc(2, 5126, 4, QStringLiteral("VEC2")),
                           acc(3, 5123, 6, QStringLiteral("SCALAR"))});

    QJsonObject image;
    image.insert(QStringLiteral("bufferView"), 4);
    image.insert(QStringLiteral("mimeType"), QStringLiteral("image/png"));
    root.insert(QStringLiteral("images"), QJsonArray{image});
    QJsonObject texObj;
    texObj.insert(QStringLiteral("source"), 0);
    root.insert(QStringLiteral("textures"), QJsonArray{texObj});

    QJsonObject mat;
    QJsonObject pbr;
    pbr.insert(QStringLiteral("baseColorFactor"), QJsonArray{1, 1, 1, 1});
    QJsonObject bct;
    bct.insert(QStringLiteral("index"), 0);
    pbr.insert(QStringLiteral("baseColorTexture"), bct);
    mat.insert(QStringLiteral("pbrMetallicRoughness"), pbr);
    mat.insert(QStringLiteral("alphaMode"), QStringLiteral("OPAQUE"));
    root.insert(QStringLiteral("materials"), QJsonArray{mat});

    QJsonObject attrs;
    attrs.insert(QStringLiteral("POSITION"), 0);
    attrs.insert(QStringLiteral("NORMAL"), 1);
    attrs.insert(QStringLiteral("TEXCOORD_0"), 2);
    QJsonObject prim;
    prim.insert(QStringLiteral("attributes"), attrs);
    prim.insert(QStringLiteral("indices"), 3);
    prim.insert(QStringLiteral("material"), 0);
    prim.insert(QStringLiteral("mode"), 4);
    QJsonObject mesh;
    mesh.insert(QStringLiteral("primitives"), QJsonArray{prim});
    root.insert(QStringLiteral("meshes"), QJsonArray{mesh});

    QJsonObject node;
    node.insert(QStringLiteral("mesh"), 0);
    root.insert(QStringLiteral("nodes"), QJsonArray{node});
    QJsonObject scene;
    scene.insert(QStringLiteral("nodes"), QJsonArray{0});
    root.insert(QStringLiteral("scenes"), QJsonArray{scene});
    root.insert(QStringLiteral("scene"), 0);

    QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    while (json.size() % 4 != 0) json.append(' ');
    while (bin.size() % 4 != 0) bin.append('\0');

    QByteArray glb;
    auto putU32 = [&](quint32 v) {
        char b[4] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff),
                     static_cast<char>((v >> 16) & 0xff), static_cast<char>((v >> 24) & 0xff)};
        glb.append(b, 4);
    };
    const quint32 total = 12 + 8 + json.size() + 8 + bin.size();
    glb.append("glTF", 4);
    putU32(2);
    putU32(total);
    putU32(static_cast<quint32>(json.size()));
    putU32(0x4E4F534A);
    glb.append(json);
    putU32(static_cast<quint32>(bin.size()));
    putU32(0x004E4942);
    glb.append(bin);
    return glb;
}

QByteArray buildB3dm(const QByteArray& glb, const QByteArray& ftJson)
{
    QByteArray ft = ftJson;
    while (ft.size() % 8 != 0) ft.append(' ');
    QByteArray out;
    auto putU32 = [&](quint32 v) {
        char b[4] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff),
                     static_cast<char>((v >> 16) & 0xff), static_cast<char>((v >> 24) & 0xff)};
        out.append(b, 4);
    };
    const quint32 total = 28 + ft.size() + glb.size();
    out.append("b3dm", 4);
    putU32(1);
    putU32(total);
    putU32(static_cast<quint32>(ft.size()));
    putU32(0);
    putU32(0);
    putU32(0);
    out.append(ft);
    out.append(glb);
    return out;
}

QByteArray buildI3dm(const QByteArray& glb, const QByteArray& ftJson, const QByteArray& ftBin)
{
    QByteArray ft = ftJson;
    while (ft.size() % 8 != 0) ft.append(' ');
    QByteArray out;
    auto putU32 = [&](quint32 v) {
        char b[4] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff),
                     static_cast<char>((v >> 16) & 0xff), static_cast<char>((v >> 24) & 0xff)};
        out.append(b, 4);
    };
    const quint32 total = 32 + ft.size() + ftBin.size() + glb.size();
    out.append("i3dm", 4);
    putU32(1);
    putU32(total);
    putU32(static_cast<quint32>(ft.size()));
    putU32(static_cast<quint32>(ftBin.size()));
    putU32(0);
    putU32(0);
    putU32(1); // embedded glTF
    out.append(ft);
    out.append(ftBin);
    out.append(glb);
    return out;
}

QByteArray buildPnts(const QByteArray& ftJson, const QByteArray& ftBin)
{
    QByteArray ft = ftJson;
    while (ft.size() % 8 != 0) ft.append(' ');
    QByteArray out;
    auto putU32 = [&](quint32 v) {
        char b[4] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff),
                     static_cast<char>((v >> 16) & 0xff), static_cast<char>((v >> 24) & 0xff)};
        out.append(b, 4);
    };
    const quint32 total = 28 + ft.size() + ftBin.size();
    out.append("pnts", 4);
    putU32(1);
    putU32(total);
    putU32(static_cast<quint32>(ft.size()));
    putU32(static_cast<quint32>(ftBin.size()));
    putU32(0);
    putU32(0);
    out.append(ft);
    out.append(ftBin);
    return out;
}

QByteArray buildCmpt(const QVector<QByteArray>& tiles)
{
    QByteArray out;
    auto putU32 = [&](quint32 v) {
        char b[4] = {static_cast<char>(v & 0xff), static_cast<char>((v >> 8) & 0xff),
                     static_cast<char>((v >> 16) & 0xff), static_cast<char>((v >> 24) & 0xff)};
        out.append(b, 4);
    };
    quint32 total = 16;
    for (const QByteArray& t : tiles) total += static_cast<quint32>(t.size());
    out.append("cmpt", 4);
    putU32(1);
    putU32(total);
    putU32(static_cast<quint32>(tiles.size()));
    for (const QByteArray& t : tiles) out.append(t);
    return out;
}

QString writeFixture(const QString& dir)
{
    const double lon = 116.4, lat = 39.9;
    const Vec3d rtc = ecefFromGeodetic(lon, lat, 0.0);
    QJsonObject ft;
    ft.insert(QStringLiteral("BATCH_LENGTH"), 1);
    ft.insert(QStringLiteral("RTC_CENTER"), QJsonArray{rtc.x, rtc.y, rtc.z});
    const QByteArray b3dm = buildB3dm(buildGlb(), QJsonDocument(ft).toJson(QJsonDocument::Compact));
    QFile tf(QDir(dir).filePath(QStringLiteral("tile.b3dm")));
    tf.open(QIODevice::WriteOnly);
    tf.write(b3dm);
    tf.close();

    const double d = 0.0005;
    const double west = (lon - d) * 3.14159265358979323846 / 180.0;
    const double south = (lat - d) * 3.14159265358979323846 / 180.0;
    const double east = (lon + d) * 3.14159265358979323846 / 180.0;
    const double north = (lat + d) * 3.14159265358979323846 / 180.0;
    QJsonObject root;
    root.insert(QStringLiteral("boundingVolume"),
                QJsonObject{{QStringLiteral("region"),
                             QJsonArray{west, south, east, north, -10, 100}}});
    root.insert(QStringLiteral("geometricError"), 0);
    root.insert(QStringLiteral("refine"), QStringLiteral("ADD"));
    root.insert(QStringLiteral("content"),
                QJsonObject{{QStringLiteral("uri"), QStringLiteral("tile.b3dm")}});
    QJsonObject ts;
    ts.insert(QStringLiteral("asset"), QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")}});
    ts.insert(QStringLiteral("geometricError"), 100);
    ts.insert(QStringLiteral("root"), root);
    const QString path = QDir(dir).filePath(QStringLiteral("tileset.json"));
    QFile jf(path);
    jf.open(QIODevice::WriteOnly);
    jf.write(QJsonDocument(ts).toJson());
    jf.close();
    return path;
}

} // namespace

class Test3DTiles : public QObject {
    Q_OBJECT
private slots:
    void ecefGeodeticRoundTrip();
    void localEnuPlacement();
    void parseB3dmAndGlb();
    void parseTileset();
    void gltfUpAxisZ();
    void legacyTilesetVersion();
    void sourceLocalLoadAndRequest();
    void traversalSelectsAndRequests();
    void traversalReplacesParentWithoutOverlap();
    void parseI3dm();
    void parsePnts();
    void parseCmpt();
    void sourceExternalTileset();
    void onlineCesiumSample();
};

void Test3DTiles::ecefGeodeticRoundTrip()
{
    const double lon = 116.3974, lat = 39.9093, h = 123.45;
    const Vec3d e = ecefFromGeodetic(lon, lat, h);
    double lon2 = 0, lat2 = 0, h2 = 0;
    geodeticFromEcef(e, lon2, lat2, h2);
    QVERIFY(std::abs(lon2 - lon) < 1e-9);
    QVERIFY(std::abs(lat2 - lat) < 1e-9);
    QVERIFY(std::abs(h2 - h) < 1e-4);

    Vec3d east, north, up;
    enuBasis(lon, lat, east, north, up);
    QVERIFY(std::abs(east.length() - 1.0) < 1e-12);
    QVERIFY(std::abs(east.dot(north)) < 1e-12);
    const Vec3d enu = ecefToEnu(e, ecefFromGeodetic(lon, lat, 0.0), east, north, up);
    QVERIFY(std::abs(enu.x) < 1e-6);
    QVERIFY(std::abs(enu.y) < 1e-6);
    QVERIFY(std::abs(enu.z - h) < 1e-3);
    const Vec3d back = enuToEcef(enu, ecefFromGeodetic(lon, lat, 0.0), east, north, up);
    QVERIFY((back - e).length() < 1e-5);
}

void Test3DTiles::localEnuPlacement()
{
    const double lon = 116.4, lat = 39.9;
    const Tile3DPlacement p = Tile3DPlacement::localEnu(lon, lat, 0.0);
    const Mat4d m = p.ecefToScene();
    const Vec3d origin = ecefFromGeodetic(lon, lat, 0.0);
    const Vec3d local = m.transformPoint(origin);
    QVERIFY(local.length() < 1e-5);

    // 100m north of anchor should map to scene y = 100 / cos(lat).
    Vec3d east, north, up;
    enuBasis(lon, lat, east, north, up);
    const Vec3d northPoint = enuToEcef({0, 100, 0}, origin, east, north, up);
    const Vec3d scene = m.transformPoint(northPoint);
    QVERIFY(std::abs(scene.x) < 1e-4);
    QVERIFY(std::abs(scene.y - 100.0 / std::cos(lat * 3.14159265358979323846 / 180.0)) < 1e-3);
    QVERIFY(std::abs(scene.z) < 1e-3);
}

void Test3DTiles::parseB3dmAndGlb()
{
    const Vec3d rtc = ecefFromGeodetic(116.4, 39.9, 10.0);
    QJsonObject ft;
    ft.insert(QStringLiteral("BATCH_LENGTH"), 1);
    ft.insert(QStringLiteral("RTC_CENTER"), QJsonArray{rtc.x, rtc.y, rtc.z});
    const QByteArray b3dm = buildB3dm(buildGlb(), QJsonDocument(ft).toJson(QJsonDocument::Compact));
    QSharedPointer<Tile3DContent> content;
    QString err;
    QVERIFY2(parseTileContent(b3dm, QUrl(QStringLiteral("file:///tmp/tile.b3dm")), content, &err),
             qPrintable(err));
    QVERIFY(content);
    QCOMPARE(content->primitives.size(), size_t(1));
    QCOMPARE(content->primitives[0].vertices.size(), size_t(4));
    QCOMPARE(content->primitives[0].indices.size(), size_t(6));
    QVERIFY(content->primitives[0].material.hasTexture);
    QVERIFY(!content->primitives[0].material.baseColorTexture.isNull());
    // RTC translation in contentToTile
    QVERIFY(std::abs(content->contentToTile.m[12] - rtc.x) < 1e-6);
    QVERIFY(std::abs(content->contentToTile.m[13] - rtc.y) < 1e-6);
    QVERIFY(std::abs(content->contentToTile.m[14] - rtc.z) < 1e-6);

    // Truncated input fails gracefully.
    QSharedPointer<Tile3DContent> bad;
    QVERIFY(!parseTileContent(b3dm.left(20), QUrl(), bad, &err));
    QVERIFY(!err.isEmpty());
}

void Test3DTiles::parseTileset()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeFixture(dir.path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray json = f.readAll();
    QString err;
    auto ts = parseTilesetJson(json, QUrl::fromLocalFile(path), &err);
    QVERIFY2(ts != nullptr, qPrintable(err));
    QCOMPARE(ts->nodeCount, 1);
    QVERIFY(ts->root);
    QCOMPARE(ts->root->boundingVolume.kind, BoundingVolume::Kind::Region);
    QVERIFY(ts->root->content);
    QVERIFY(ts->root->content->resolvedUrl.endsWith(QStringLiteral("tile.b3dm")));
    double lon = 0, lat = 0, h = 0;
    QVERIFY(tilesetRootCenterWgs84(*ts, lon, lat, h));
    QVERIFY(std::abs(lon - 116.4) < 1e-3);
    QVERIFY(std::abs(lat - 39.9) < 1e-3);

    // Invalid version fails.
    QVERIFY(!parseTilesetJson("{\"asset\":{\"version\":\"2.0\"},\"root\":{}}", QUrl(), &err));
}

void Test3DTiles::gltfUpAxisZ()
{
    QSharedPointer<Tile3DContent> yUp;
    QSharedPointer<Tile3DContent> zUp;
    QString err;
    const QByteArray glb = buildGlb();
    QVERIFY2(parseGlb(glb, QUrl(QStringLiteral("file:///tmp/tile.glb")), yUp, &err),
             qPrintable(err));
    QVERIFY(yUp);
    // Default glTF Y-up applies Rx(+90°): Y axis maps onto Z.
    QVERIFY(std::abs(yUp->contentToTile.m[5]) < 1e-9);
    QVERIFY(std::abs(yUp->contentToTile.m[10]) < 1e-9);

    GltfLoadOptions opts;
    opts.gltfUpAxis = QStringLiteral("Z");
    QVERIFY2(parseGlb(glb, QUrl(QStringLiteral("file:///tmp/tile.glb")), zUp, &err, opts),
             qPrintable(err));
    QVERIFY(zUp);
    // tileset asset.gltfUpAxis="Z" leaves the content in Z-up unchanged.
    QVERIFY(std::abs(zUp->contentToTile.m[5] - 1.0) < 1e-9);
    QVERIFY(std::abs(zUp->contentToTile.m[10] - 1.0) < 1e-9);
}

void Test3DTiles::legacyTilesetVersion()
{
    const QByteArray json = QByteArrayLiteral(
        "{\"asset\":{\"version\":\"0.0\",\"gltfUpAxis\":\"Z\"},"
        "\"geometricError\":10,"
        "\"root\":{\"boundingVolume\":{\"sphere\":[0,0,0,10]},"
        "\"geometricError\":10,\"content\":{\"uri\":\"tile.b3dm\"}}}");
    QString err;
    auto ts = parseTilesetJson(json, QUrl(QStringLiteral("http://example.test/tileset.json")), &err);
    QVERIFY2(ts != nullptr, qPrintable(err));
    QCOMPARE(ts->version, QStringLiteral("0.0"));
    QCOMPARE(ts->gltfUpAxis, QStringLiteral("Z"));
    QVERIFY(ts->root);
    QCOMPARE(ts->root->gltfUpAxis, QStringLiteral("Z"));
}

void Test3DTiles::sourceLocalLoadAndRequest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeFixture(dir.path());
    Tile3DSource src;
    src.setDiskCacheEnabled(false);
    src.setLocalPath(path);
    QSignalSpy loadedSpy(&src, &Tile3DSource::tilesetLoaded);
    QSignalSpy failedSpy(&src, &Tile3DSource::tilesetLoadFailed);
    QSignalSpy contentSpy(&src, &Tile3DSource::tileContentReady);
    src.load();
    QTRY_VERIFY_WITH_TIMEOUT(loadedSpy.count() == 1 || failedSpy.count() == 1, 5000);
    QCOMPARE(failedSpy.count(), 0);
    QVERIFY(src.isLoaded());
    QVERIFY(src.tileset() && src.tileset()->root);
    src.requestTile(QStringLiteral("0"), 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(contentSpy.count() >= 1, 5000);
    auto content = src.content(QStringLiteral("0"));
    QVERIFY(content != nullptr);
    QVERIFY(!content->primitives.empty());
}

void Test3DTiles::traversalSelectsAndRequests()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = writeFixture(dir.path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    auto ts = parseTilesetJson(f.readAll(), QUrl::fromLocalFile(path));
    QVERIFY(ts);

    const Tile3DPlacement placement = Tile3DPlacement::localEnu(116.4, 39.9, 0.0);
    Tile3DViewState view;
    view.eyeScene = {0, 0, 1000};
    QMatrix4x4 ortho;
    ortho.ortho(-2000.f, 2000.f, -2000.f, 2000.f, -5000.f, 5000.f);
    view.sceneToClip = ortho;
    view.orthographic = true;
    view.orthoResolutionMetersPerPx = 1.0;
    view.sceneToMeters = 1.0;
    view.maxScreenSpaceError = 16.0;
    view.maxVisibleTiles = 64;

    // Not ready -> request emitted, no item.
    auto r1 = traverseTile3DTree(ts, placement, view, [](const QString&) { return false; }, false);
    QVERIFY(r1.requests.size() >= 1);
    QVERIFY(r1.items.isEmpty());

    // Ready -> selected.
    auto r2 = traverseTile3DTree(ts, placement, view, [](const QString&) { return true; }, false);
    QCOMPARE(r2.items.size(), 1);
    QCOMPARE(r2.items[0].node->id, QStringLiteral("0"));
}

void Test3DTiles::traversalReplacesParentWithoutOverlap()
{
    const Vec3d center = ecefFromGeodetic(116.4, 39.9, 0.0);
    auto makeJson = [&](bool refineAdd, int childCount, int culledChild = -1) {
        QJsonObject root;
        root.insert(QStringLiteral("geometricError"), 100.0);
        root.insert(QStringLiteral("refine"), refineAdd ? QStringLiteral("ADD")
                                                        : QStringLiteral("REPLACE"));
        root.insert(QStringLiteral("boundingVolume"),
                    QJsonObject{{QStringLiteral("sphere"),
                                 QJsonArray{center.x, center.y, center.z, 100.0}}});
        root.insert(QStringLiteral("content"),
                    QJsonObject{{QStringLiteral("uri"), QStringLiteral("root.b3dm")}});
        QJsonArray children;
        for (int i = 0; i < childCount; ++i) {
            const double off = (i == culledChild) ? 100000.0 : 0.0;
            QJsonObject child;
            child.insert(QStringLiteral("geometricError"), 0.0);
            child.insert(QStringLiteral("refine"), QStringLiteral("REPLACE"));
            child.insert(QStringLiteral("boundingVolume"),
                         QJsonObject{{QStringLiteral("sphere"),
                                      QJsonArray{center.x + off, center.y, center.z, 50.0}}});
            child.insert(QStringLiteral("content"),
                         QJsonObject{{QStringLiteral("uri"),
                                      QStringLiteral("child%1.b3dm").arg(i)}});
            children.append(child);
        }
        root.insert(QStringLiteral("children"), children);
        QJsonObject doc;
        doc.insert(QStringLiteral("asset"), QJsonObject{{QStringLiteral("version"),
                                                         QStringLiteral("1.0")}});
        doc.insert(QStringLiteral("geometricError"), 100.0);
        doc.insert(QStringLiteral("root"), root);
        return QJsonDocument(doc).toJson(QJsonDocument::Compact);
    };

    const Tile3DPlacement placement = Tile3DPlacement::localEnu(116.4, 39.9, 0.0);
    Tile3DViewState view;
    view.eyeScene = {0, 0, 1000};
    QMatrix4x4 ortho;
    ortho.ortho(-2000.f, 2000.f, -2000.f, 2000.f, -5000.f, 5000.f);
    view.sceneToClip = ortho;
    view.orthographic = true;
    view.orthoResolutionMetersPerPx = 1.0;
    view.sceneToMeters = 1.0;
    view.maxScreenSpaceError = 16.0;

    QString err;
    auto tsReplace = parseTilesetJson(makeJson(false, 1),
                                      QUrl(QStringLiteral("http://example.test/tileset.json")),
                                      &err);
    QVERIFY2(tsReplace != nullptr, qPrintable(err));

    // Both ready: child replaces parent, parent is not drawn alongside it.
    auto r1 = traverseTile3DTree(tsReplace, placement, view,
                                 [](const QString&) { return true; }, true);
    QCOMPARE(r1.items.size(), 1);
    QCOMPARE(r1.items[0].node->id, QStringLiteral("0.0"));
    QVERIFY(!r1.items[0].placeholder);

    // Parent ready, child missing: parent fallback covers the area with placeholder.
    auto r2 = traverseTile3DTree(tsReplace, placement, view,
                                 [](const QString& id) { return id == QLatin1String("0"); },
                                 true);
    QCOMPARE(r2.items.size(), 1);
    QCOMPARE(r2.items[0].node->id, QStringLiteral("0"));
    QVERIFY(r2.items[0].placeholder);
    QVERIFY(std::any_of(r2.requests.begin(), r2.requests.end(),
                        [](const Tile3DRequest& q) { return q.node->id == QLatin1String("0.0"); }));

    // Two children, only one ready, parent ready: parent placeholder fills the
    // hole while the ready child is still drawn.
    auto tsTwo = parseTilesetJson(makeJson(false, 2),
                                  QUrl(QStringLiteral("http://example.test/tileset.json")),
                                  &err);
    QVERIFY2(tsTwo != nullptr, qPrintable(err));
    auto r3 = traverseTile3DTree(
        tsTwo, placement, view,
        [](const QString& id) { return id == QLatin1String("0") || id == QLatin1String("0.0"); },
        true);
    QCOMPARE(r3.items.size(), 2);
    bool hasParentPlaceholder = false;
    bool hasReadyChild = false;
    for (const Tile3DRenderItem& it : r3.items) {
        if (it.node->id == QLatin1String("0")) {
            hasParentPlaceholder = it.placeholder;
        } else if (it.node->id == QLatin1String("0.0")) {
            hasReadyChild = !it.placeholder;
        }
    }
    QVERIFY(hasParentPlaceholder);
    QVERIFY(hasReadyChild);
    QVERIFY(std::any_of(r3.requests.begin(), r3.requests.end(),
                        [](const Tile3DRequest& q) { return q.node->id == QLatin1String("0.1"); }));

    // All children ready: parent is not emitted at all.
    auto r3all = traverseTile3DTree(tsTwo, placement, view,
                                    [](const QString&) { return true; }, true);
    QCOMPARE(r3all.items.size(), 2);
    for (const Tile3DRenderItem& it : r3all.items) {
        QVERIFY(it.node->id != QLatin1String("0"));
        QVERIFY(!it.placeholder);
    }

    // A culled child is complete and must not keep the parent placeholder.
    auto tsCull = parseTilesetJson(makeJson(false, 2, 1),
                                   QUrl(QStringLiteral("http://example.test/tileset.json")),
                                   &err);
    QVERIFY2(tsCull != nullptr, qPrintable(err));
    auto rCull = traverseTile3DTree(tsCull, placement, view,
                                    [](const QString&) { return true; }, true);
    QCOMPARE(rCull.items.size(), 1);
    QCOMPARE(rCull.items[0].node->id, QStringLiteral("0.0"));
    QVERIFY(!rCull.items[0].placeholder);

    // Parent not ready, one child ready: parent is requested, child is drawn.
    auto rParentMissing = traverseTile3DTree(
        tsTwo, placement, view,
        [](const QString& id) { return id == QLatin1String("0.0"); }, true);
    QCOMPARE(rParentMissing.items.size(), 1);
    QCOMPARE(rParentMissing.items[0].node->id, QStringLiteral("0.0"));
    QVERIFY(!rParentMissing.items[0].placeholder);
    QVERIFY(std::any_of(rParentMissing.requests.begin(), rParentMissing.requests.end(),
                        [](const Tile3DRequest& q) { return q.node->id == QLatin1String("0"); }));

    // ADD keeps the parent as an additive layer; neither is a placeholder.
    auto tsAdd = parseTilesetJson(makeJson(true, 1),
                                  QUrl(QStringLiteral("http://example.test/tileset.json")),
                                  &err);
    QVERIFY2(tsAdd != nullptr, qPrintable(err));
    auto r4 = traverseTile3DTree(tsAdd, placement, view,
                                 [](const QString&) { return true; }, true);
    QCOMPARE(r4.items.size(), 2);
    for (const Tile3DRenderItem& it : r4.items) {
        QVERIFY(!it.placeholder);
    }
}

void Test3DTiles::parseI3dm()
{
    const Vec3d rtc = ecefFromGeodetic(116.4, 39.9, 0.0);
    QJsonObject ft;
    ft.insert(QStringLiteral("INSTANCES"), 2);
    ft.insert(QStringLiteral("RTC_CENTER"), QJsonArray{rtc.x, rtc.y, rtc.z});
    ft.insert(QStringLiteral("POSITION"), QJsonObject{{QStringLiteral("byteOffset"), 0}});
    QByteArray bin(2 * 12, '\0');
    auto setF = [&](int off, float v) { std::memcpy(bin.data() + off, &v, 4); };
    setF(0, 0.f); setF(4, 0.f); setF(8, 0.f);
    setF(12, 100.f); setF(16, 0.f); setF(20, 0.f);
    const QByteArray i3dm = buildI3dm(buildGlb(), QJsonDocument(ft).toJson(QJsonDocument::Compact), bin);
    QSharedPointer<Tile3DContent> content;
    QString err;
    QVERIFY2(parseTileContent(i3dm, QUrl(QStringLiteral("file:///tmp/inst.i3dm")), content, &err),
             qPrintable(err));
    QVERIFY(content);
    QCOMPARE(content->kind, Tile3DContent::Kind::Instanced);
    QCOMPARE(content->instanceTransforms.size(), size_t(2));
    QVERIFY(!content->primitives.empty());
    QVERIFY(std::abs(content->instanceTransforms[1].m[12] - (rtc.x + 100.0)) < 1e-6);
}

void Test3DTiles::parsePnts()
{
    QJsonObject ft;
    ft.insert(QStringLiteral("POINTS_LENGTH"), 3);
    ft.insert(QStringLiteral("POSITION"), QJsonObject{{QStringLiteral("byteOffset"), 0}});
    ft.insert(QStringLiteral("RGB"), QJsonObject{{QStringLiteral("byteOffset"), 36}});
    QByteArray bin(36 + 9, '\0');
    auto setF = [&](int off, float v) { std::memcpy(bin.data() + off, &v, 4); };
    const float pos[9] = {0, 0, 0, 1, 2, 3, 4, 5, 6};
    for (int i = 0; i < 9; ++i) setF(i * 4, pos[i]);
    bin[36] = char(255); bin[37] = 0; bin[38] = 0;
    bin[39] = 0; bin[40] = char(255); bin[41] = 0;
    bin[42] = 0; bin[43] = 0; bin[44] = char(255);
    const QByteArray pnts = buildPnts(QJsonDocument(ft).toJson(QJsonDocument::Compact), bin);
    QSharedPointer<Tile3DContent> content;
    QString err;
    QVERIFY2(parseTileContent(pnts, QUrl(QStringLiteral("file:///tmp/p.pnts")), content, &err),
             qPrintable(err));
    QVERIFY(content);
    QCOMPARE(content->kind, Tile3DContent::Kind::PointCloud);
    QCOMPARE(content->points.size(), size_t(3));
    QCOMPARE(int(content->points[1].px), 1);
    QCOMPARE(int(content->points[1].py), 2);
    QCOMPARE(int(content->points[1].g), 255);
    QCOMPARE(int(content->points[2].b), 255);
}

void Test3DTiles::parseCmpt()
{
    const Vec3d rtc = ecefFromGeodetic(116.4, 39.9, 0.0);
    QJsonObject ft;
    ft.insert(QStringLiteral("BATCH_LENGTH"), 1);
    ft.insert(QStringLiteral("RTC_CENTER"), QJsonArray{rtc.x, rtc.y, rtc.z});
    const QByteArray b3dm = buildB3dm(buildGlb(), QJsonDocument(ft).toJson(QJsonDocument::Compact));
    const QByteArray cmpt = buildCmpt({b3dm, b3dm});
    QSharedPointer<Tile3DContent> content;
    QString err;
    QVERIFY2(parseTileContent(cmpt, QUrl(QStringLiteral("file:///tmp/c.cmpt")), content, &err),
             qPrintable(err));
    QVERIFY(content);
    QCOMPARE(content->primitives.size(), size_t(2));
    QVERIFY(std::abs(content->contentToTile.m[12]) < 1e-6);
}

void Test3DTiles::sourceExternalTileset()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir rootDir(dir.path());
    QVERIFY(rootDir.mkpath(QStringLiteral("sub")));
    writeFixture(rootDir.filePath(QStringLiteral("sub")));
    const double lon = 116.4, lat = 39.9, d = 0.0005;
    auto region = QJsonArray{lon * 3.14159265358979323846 / 180.0 - 1e-5,
                             lat * 3.14159265358979323846 / 180.0 - 1e-5,
                             lon * 3.14159265358979323846 / 180.0 + 1e-5,
                             lat * 3.14159265358979323846 / 180.0 + 1e-5, -10, 100};
    QJsonObject root;
    root.insert(QStringLiteral("boundingVolume"), QJsonObject{{QStringLiteral("region"), region}});
    root.insert(QStringLiteral("geometricError"), 100);
    root.insert(QStringLiteral("refine"), QStringLiteral("ADD"));
    root.insert(QStringLiteral("content"), QJsonObject{{QStringLiteral("uri"), QStringLiteral("sub/tileset.json")}});
    QJsonObject ts;
    ts.insert(QStringLiteral("asset"), QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")}});
    ts.insert(QStringLiteral("geometricError"), 100);
    ts.insert(QStringLiteral("root"), root);
    const QString rootPath = rootDir.filePath(QStringLiteral("tileset.json"));
    QFile f(rootPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QJsonDocument(ts).toJson());
    f.close();

    Tile3DSource src;
    src.setDiskCacheEnabled(false);
    src.setLocalPath(rootPath);
    QSignalSpy loadedSpy(&src, &Tile3DSource::tilesetLoaded);
    QSignalSpy contentSpy(&src, &Tile3DSource::tileContentReady);
    src.load();
    QTRY_VERIFY_WITH_TIMEOUT(loadedSpy.count() == 1, 5000);
    src.requestTile(QStringLiteral("0"), 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(contentSpy.count() >= 1, 5000);
    auto node = src.tileset()->nodeIndex.value(QStringLiteral("0"));
    QVERIFY(node);
    QVERIFY(node->externalTilesetLoaded);
    QVERIFY(!node->contentIsExternalTileset);
    QVERIFY(node->content && node->content->resolvedUrl.endsWith(QStringLiteral("tile.b3dm")));
    src.requestTile(QStringLiteral("0"), 1.0);
    QTRY_VERIFY_WITH_TIMEOUT(src.hasContent(QStringLiteral("0")), 5000);
    QVERIFY(!src.content(QStringLiteral("0"))->primitives.empty());
}

void Test3DTiles::onlineCesiumSample()
{
    if (qEnvironmentVariableIsEmpty("MLQT_TEST_ONLINE")) {
        QSKIP("Set MLQT_TEST_ONLINE=1 to run online 3D Tiles test");
    }
    Tile3DSource src;
    src.setDiskCacheEnabled(false);
    src.setUrl(QStringLiteral(
        "https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json"));
    QSignalSpy loadedSpy(&src, &Tile3DSource::tilesetLoaded);
    QSignalSpy failedSpy(&src, &Tile3DSource::tilesetLoadFailed);
    QSignalSpy contentSpy(&src, &Tile3DSource::tileContentReady);
    QSignalSpy tileFailSpy(&src, &Tile3DSource::tileContentFailed);
    src.load();
    QTRY_VERIFY_WITH_TIMEOUT(loadedSpy.count() == 1 || failedSpy.count() == 1, 30000);
    if (failedSpy.count() > 0) {
        QSKIP(qPrintable(failedSpy.at(0).at(0).toString()));
    }
    QVERIFY(src.tileset() && src.tileset()->root);
    QVERIFY(src.tileset()->nodeCount >= 5);
    src.requestTile(QStringLiteral("0"), 10.0);
    QTRY_VERIFY_WITH_TIMEOUT(contentSpy.count() >= 1 || tileFailSpy.count() >= 1, 30000);
    if (tileFailSpy.count() > 0) {
        QFAIL(qPrintable(tileFailSpy.at(0).at(1).toString()));
    }
    auto content = src.content(QStringLiteral("0"));
    QVERIFY(content != nullptr);
    QVERIFY(!content->primitives.empty());
    QVERIFY(content->primitives[0].vertices.size() > 0);
}

QTEST_MAIN(Test3DTiles)
#include "test_3dtiles.moc"
