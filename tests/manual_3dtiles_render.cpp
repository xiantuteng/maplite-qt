#include "maplite/qt/MapWidget.h"
#include "maplite/core/View.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/Tiles3D/Tile3DSource.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QSurfaceFormat>
#include <QTimer>
#include <QDebug>
#include <QFileInfo>

using namespace maplite;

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

    const QString url = argc > 1 ? QString::fromLocal8Bit(argv[1])
        : QStringLiteral("https://sandcastle.cesium.com/SampleData/Cesium3DTiles/Tilesets/Tileset/tileset.json");
    const QString outPath = argc > 2 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("/tmp/3dtiles_render.png");
    const bool mode3d = argc > 3 && QString::fromLocal8Bit(argv[3]) == "3d";

    // Headers from env: newline separated "Name: Value" entries.
    QHash<QString, QString> headers;
    const QString headerEnv = qEnvironmentVariable("MLQT_TILES3D_HEADERS");
    for (const QString& rawLine : headerEnv.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const int colon = rawLine.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            headers.insert(rawLine.left(colon).trimmed(), rawLine.mid(colon + 1).trimmed());
        }
    }

    qt::MapWidget w;
    w.resize(1100, 760);
    w.show();
    w.setVerticalExaggeration(1.0);
    w.setOnlineTerrainEnabled(false);
    w.setBaseMapPreset(static_cast<int>(source::BaseMapPreset::OfflineGrid));
    if (mode3d) {
        w.setViewMode(ViewMode::Mode3D);
    }
    const bool isLocal = !(url.startsWith("http://") || url.startsWith("https://"));
    double lon = isLocal ? 116.3974 : -75.6121;
    double lat = isLocal ? 39.9093 : 40.0425;
    double zoom = isLocal ? 18.0 : 17.0;
    double pitch = 50.0;
    if (argc > 6) {
        lon = QString::fromLocal8Bit(argv[4]).toDouble();
        lat = QString::fromLocal8Bit(argv[5]).toDouble();
        zoom = QString::fromLocal8Bit(argv[6]).toDouble();
    }
    if (argc > 7) {
        pitch = QString::fromLocal8Bit(argv[7]).toDouble();
    }
    w.flyTo(lon, lat, zoom, pitch);
    w.setPitchDeg(pitch);
    QObject::connect(&w, &qt::MapWidget::tiles3DLoaded, [&](const QString& u, int n) {
        qInfo() << "tiles3DLoaded" << u << n;
    });
    QObject::connect(&w, &qt::MapWidget::tiles3DLoadFailed, [&](const QString& e) {
        qWarning() << "tiles3DLoadFailed" << e;
    });
    w.load3DTiles(url, qQNaN(), qQNaN(), headers);
    if (auto* src = w.tile3DSource()) {
        QObject::connect(src, &source::Tile3DSource::tileContentFailed, [](const QString& id, const QString& e) {
            qWarning() << "tileContentFailed" << id << e;
        });
        QObject::connect(src, &source::Tile3DSource::progressChanged, [](int loaded, int requested) {
            qInfo() << "progress" << loaded << "/" << requested;
        });
    }

    int frames = 0;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        ++frames;
        auto* src = w.tile3DSource();
        if (frames > 2 && src && src->isLoaded()) {
            const bool settled = src->loadedTileCount() > 0
                && src->pendingRequestCount() == 0 && src->inflightRequestCount() == 0
                && !w.renderer()->tile3DRenderer().hasPendingUploads();
            if (settled || frames > 120) {
                timer.stop();
                QTimer::singleShot(1200, [&, src]() {
                    const QImage img = w.grabFramebuffer();
                    img.save(outPath);
                    qInfo() << "saved" << outPath << img.size()
                            << "loadedTiles" << (src ? src->loadedTileCount() : -1)
                            << "pending" << (src ? src->pendingRequestCount() : -1)
                            << "inflight" << (src ? src->inflightRequestCount() : -1)
                            << "lastError" << (src ? src->lastError() : QString())
                            << "memMB" << (src ? src->memoryCacheBytes() / (1024.0 * 1024.0) : -1.0)
                            << "visible" << w.renderer()->tile3DRenderer().visibleTileCount()
                            << "gpuEntries" << w.renderer()->tile3DRenderer().cachedGpuEntryCount()
                            << "gpuMB" << w.renderer()->tile3DRenderer().cachedGpuBytes() / (1024.0 * 1024.0);
                    app.quit();
                });
            }
        }
    });
    timer.start(250);
    QTimer::singleShot(60000, [&]() {
        auto* src = w.tile3DSource();
        qWarning() << "timeout; loaded" << (src ? src->loadedTileCount() : -1)
                   << "pending" << (src ? src->pendingRequestCount() : -1)
                   << "inflight" << (src ? src->inflightRequestCount() : -1)
                   << "error" << (src ? src->lastError() : QString());
        w.grabFramebuffer().save(outPath);
        app.quit();
    });
    return app.exec();
}
