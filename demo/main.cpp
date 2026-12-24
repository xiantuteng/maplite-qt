#include "MainWindow.h"
#include "maplite/MapLiteQtConfig.h"
#include "maplite/qt/QtCompat.h"

#include <QApplication>
#include <QIcon>
#include <QSurfaceFormat>

int main(int argc, char* argv[])
{
    maplite::qt::configureHighDpi();

    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("MapLiteQt"));
    QCoreApplication::setApplicationName(QStringLiteral("MapLiteQt Demo"));
    QCoreApplication::setApplicationVersion(QStringLiteral(MLQT_VERSION_STRING));
    app.setWindowIcon(QIcon(QStringLiteral(":/maplite-qt.png")));
    maplite::qt::registerMetaTypes();

    MainWindow w;
    w.resize(1480, 920);
    w.show();
    return app.exec();
}
