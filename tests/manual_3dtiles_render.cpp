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
    if (isLocal) {
        w.flyTo(116.3974, 39.9093, 18.0, 50.0);
    } else {
        w.flyTo(-75.6121, 40.0425, 17.0, 50.0);
    }
    w.setPitchDeg(50.0);
    QObject::connect(&w, &qt::MapWidget::tiles3DLoaded, [&](const QString& u, int n) {
        qInfo() << "tiles3DLoaded" << u << n;
    });
    QObject::connect(&w, &qt::MapWidget::tiles3DLoadFailed, [&](const QString& e) {
        qWarning() << "tiles3DLoadFailed" << e;
    });
    w.load3DTiles(url);

    int frames = 0;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        ++frames;
        auto* src = w.tile3DSource();
        if (frames > 2 && src && src->isLoaded()) {
            if (src->loadedTileCount() > 0 || frames > 20) {
                timer.stop();
                QTimer::singleShot(1200, [&, src]() {
                    const QImage img = w.grabFramebuffer();
                    img.save(outPath);
                    qInfo() << "saved" << outPath << img.size()
                            << "loadedTiles" << (src ? src->loadedTileCount() : -1)
                            << "visible" << w.renderer()->tile3DRenderer().visibleTileCount()
                            << "gpuEntries" << w.renderer()->tile3DRenderer().cachedGpuEntryCount();
                    app.quit();
                });
            }
        }
    });
    timer.start(250);
    QTimer::singleShot(20000, [&]() {
        qWarning() << "timeout; loaded" << (w.tile3DSource() ? w.tile3DSource()->loadedTileCount() : -1);
        w.grabFramebuffer().save(outPath);
        app.quit();
    });
    return app.exec();
}
