#include "maplite/core/Ecef.h"
#include "maplite/core/View.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/Tiles3D/Tile3DSource.h"
#include "maplite/source/Tiles3D/Tile3DTraversal.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSurfaceFormat>
#include <QTimer>
#include <QtMath>
#include <QDebug>
#include <cmath>

using namespace maplite;

static double benchmarkTraversal()
{
    const proj::Vec3d anchorEcef = proj::ecefFromGeodetic(116.4, 39.9, 0.0);
    proj::Vec3d east, north, up;
    proj::enuBasis(116.4, 39.9, east, north, up);
    // Build a synthetic balanced 4-ary tree of ~1365 nodes with ECEF box bounds.
    auto makeNode = [&](const QString& id, int depth, const QVector3D& center, double half) {
        auto n = QSharedPointer<source::Tile3DNode>::create();
        n->id = id;
        n->depth = depth;
        n->geometricError = depth >= 3 ? 0.0 : 100.0 / double(1 << depth);
        n->refineAdd = false;
        n->worldEcef = Mat4d::identity();
        n->boundingVolume.kind = source::BoundingVolume::Kind::Box;
        const proj::Vec3d c = anchorEcef + east * center.x() + north * center.y() + up * center.z();
        const proj::Vec3d hx = east * half;
        const proj::Vec3d hy = north * half;
        const proj::Vec3d hz = up * half;
        n->boundingVolume.box[0] = c.x; n->boundingVolume.box[1] = c.y; n->boundingVolume.box[2] = c.z;
        n->boundingVolume.box[3] = hx.x; n->boundingVolume.box[4] = hx.y; n->boundingVolume.box[5] = hx.z;
        n->boundingVolume.box[6] = hy.x; n->boundingVolume.box[7] = hy.y; n->boundingVolume.box[8] = hy.z;
        n->boundingVolume.box[9] = hz.x; n->boundingVolume.box[10] = hz.y; n->boundingVolume.box[11] = hz.z;
        auto ref = QSharedPointer<source::TileContentRef>::create();
        ref->uri = QStringLiteral("tile.b3dm");
        ref->resolvedUrl = QStringLiteral("file:///tmp/tile.b3dm");
        ref->tileId = id;
        n->content = ref;
        n->contents.push_back(ref);
        return n;
    };
    auto root = makeNode(QStringLiteral("0"), 0, QVector3D(0, 0, 0), 500.f);
    std::function<void(const QSharedPointer<source::Tile3DNode>&, int)> build =
        [&](const QSharedPointer<source::Tile3DNode>& n, int depth) {
            if (depth >= 4) return;
            const int childCount = depth == 3 ? 0 : 4;
            for (int i = 0; i < childCount; ++i) {
                const float dx = (i & 1) ? 1.f : -1.f;
                const float dy = (i & 2) ? 1.f : -1.f;
                const float half = 250.f / float(1 << depth);
                auto c = makeNode(n->id + QLatin1Char('.') + QString::number(i), depth + 1,
                                  QVector3D(dx * half * 0.5f, dy * half * 0.5f, 0.f), half * 0.45f);
                n->children.push_back(c);
                build(c, depth + 1);
            }
        };
    build(root, 0);
    auto ts = QSharedPointer<source::Tileset>::create();
    ts->version = QStringLiteral("1.0");
    ts->root = root;
    const source::Tile3DPlacement placement = source::Tile3DPlacement::localEnu(116.4, 39.9, 0.0);
    source::Tile3DViewState view;
    view.eyeScene = {0, 0, 1200};
    QMatrix4x4 ortho;
    ortho.ortho(-1200.f, 1200.f, -1200.f, 1200.f, -5000.f, 5000.f);
    view.sceneToClip = ortho;
    view.orthographic = true;
    view.orthoResolutionMetersPerPx = 0.5;
    view.sceneToMeters = 1.0;
    view.maxScreenSpaceError = 16.0;
    view.maxVisibleTiles = 512;
    QElapsedTimer t;
    t.start();
    int items = 0;
    const int iterations = 1000;
    for (int i = 0; i < iterations; ++i) {
        auto r = source::traverseTile3DTree(ts, placement, view,
                                            [](const QString&) { return true; }, true);
        items += r.items.size();
    }
    const double ms = t.nsecsElapsed() / 1e6;
    qInfo().noquote() << QStringLiteral("traversal: %1 iterations, %2 nodes, avg %3 ms, avg visible %4")
                             .arg(iterations)
                             .arg(1365)
                             .arg(ms / iterations, 0, 'f', 3)
                             .arg(double(items) / iterations, 0, 'f', 1);
    return ms / iterations;
}

int main(int argc, char** argv)
{
    qt::configureHighDpi();
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(fmt);
    QApplication app(argc, argv);
    qt::registerMetaTypes();

    benchmarkTraversal();

    const QString url = argc > 1 ? QString::fromLocal8Bit(argv[1])
        : QStringLiteral("https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json");
    const bool mode3d = argc > 2 && QString::fromLocal8Bit(argv[2]) == "3d";

    qt::MapWidget w;
    w.resize(1280, 800);
    w.show();
    w.setVerticalExaggeration(1.0);
    w.setOnlineTerrainEnabled(false);
    w.setBaseMapPreset(static_cast<int>(source::BaseMapPreset::OfflineGrid));
    if (mode3d) {
        w.setViewMode(ViewMode::Mode3D);
    }
    const bool isLocal = !(url.startsWith("http://") || url.startsWith("https://"));
    if (isLocal) {
        w.flyTo(116.3974, 39.9093, 18.0, 50.0);
    } else {
        w.flyTo(-75.6121, 40.0425, 17.0, 50.0);
    }
    w.setPitchDeg(50.0);

    QElapsedTimer loadTimer;
    loadTimer.start();
    w.load3DTiles(url);
    QObject::connect(&w, &qt::MapWidget::tiles3DLoadFailed, [&](const QString& e) {
        qWarning() << "load failed:" << e;
        app.quit();
    });

    auto* poll = new QTimer(&w);
    QObject::connect(poll, &QTimer::timeout, [&]() {
        auto* src = w.tile3DSource();
        if (!src || !src->isLoaded()) return;
        const int expected = src->tileset() ? src->tileset()->nodeCount : 0;
        if (src->loadedTileCount() < expected && loadTimer.elapsed() < 15000) return;
        poll->stop();
        const double loadMs = loadTimer.nsecsElapsed() / 1e6;
        qInfo().noquote() << QStringLiteral("loaded %1/%2 tiles in %3 ms, source memory %4 KB")
                                 .arg(src->loadedTileCount()).arg(expected)
                                 .arg(loadMs, 0, 'f', 1)
                                 .arg(src->memoryCacheBytes() / 1024.0, 0, 'f', 1);

        // Warm up and benchmark synchronous repaint frames.
        for (int i = 0; i < 5; ++i) {
            w.repaint();
            QCoreApplication::processEvents();
        }
        const int frames = 120;
        QElapsedTimer frameTimer;
        frameTimer.start();
        for (int i = 0; i < frames; ++i) {
            w.repaint();
            QCoreApplication::processEvents();
        }
        const double frameMs = frameTimer.nsecsElapsed() / 1e6;
        const double avg = frameMs / frames;
        auto& tr = w.renderer()->tile3DRenderer();
        qInfo().noquote() << QStringLiteral("render: %1 frames in %2 ms, avg %3 ms, %4 FPS, visible %5, gpuEntries %6, gpuCache %7 KB")
                                 .arg(frames).arg(frameMs, 0, 'f', 1)
                                 .arg(avg, 0, 'f', 2)
                                 .arg(1000.0 / std::max(0.01, avg), 0, 'f', 1)
                                 .arg(tr.visibleTileCount())
                                 .arg(tr.cachedGpuEntryCount())
                                 .arg(tr.cachedGpuBytes() / 1024.0, 0, 'f', 1);
        app.quit();
    });
    poll->start(100);
    QTimer::singleShot(25000, [&]() {
        qWarning() << "benchmark timeout";
        app.quit();
    });
    return app.exec();
}
