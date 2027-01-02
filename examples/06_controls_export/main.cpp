#include "maplite/core/Projection.h"
#include "maplite/qt/MapSyncGroup.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/qt/QtCompat.h"
#include "maplite/source/XYZTileSource.h"

#include <QApplication>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QToolBar>

int main(int argc, char* argv[])
{
    maplite::qt::configureHighDpi();
    QSurfaceFormat fmt;
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);
    fmt.setSamples(4);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);

    QMainWindow window;
    window.setWindowTitle(QStringLiteral("MapLiteQt 示例 06：控件、浮层、多图联动与导出"));
    window.resize(1240, 740);

    // 1. 双视图联动
    auto* splitter = new QSplitter(Qt::Horizontal, &window);
    auto* leftMap = new maplite::qt::MapWidget(splitter);
    auto* rightMap = new maplite::qt::MapWidget(splitter);
    leftMap->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    rightMap->setBaseMapPreset(static_cast<int>(maplite::source::BaseMapPreset::OfflineGrid));
    leftMap->setCenterLon(116.3974);
    leftMap->setCenterLat(39.9093);
    leftMap->setZoom(11.0);
    rightMap->setCenterLon(116.3974);
    rightMap->setCenterLat(39.9093);
    rightMap->setZoom(11.0);

    splitter->addWidget(leftMap);
    splitter->addWidget(rightMap);
    window.setCentralWidget(splitter);

    auto* syncGroup = new maplite::qt::MapSyncGroup(&window);
    syncGroup->addMap(leftMap);
    syncGroup->addMap(rightMap);

    // 2. 在左侧地图挂载内置控件
    leftMap->addScaleLineControl(maplite::ControlPosition::BottomLeft);
    leftMap->addZoomSliderControl(maplite::ControlPosition::BottomRight);
    leftMap->addRotateControl(maplite::ControlPosition::TopRight);
    leftMap->addMousePositionControl(maplite::ControlPosition::BottomLeft);
    leftMap->addAttributionControl(maplite::ControlPosition::BottomRight);

    // 3. 在地图上挂载地理坐标弹窗 Overlay
    auto* popupLabel = new QLabel(QStringLiteral("<b>北京天安门</b><br/>116.3974, 39.9093"));
    popupLabel->setStyleSheet(QStringLiteral(
        "QLabel { background: rgba(255,255,255,235); border: 1px solid #1976D2;"
        " border-radius: 6px; padding: 6px 10px; color: #212121; }"));
    leftMap->showOverlayPopup(QStringLiteral("beijing-popup"),
                              popupLabel,
                              maplite::proj::fromLonLat(116.3974, 39.9093));

    // 4. 工具栏：书签、状态 URL、导出 PNG / PDF
    auto* status = window.statusBar();
    QToolBar* bar = window.addToolBar(QStringLiteral("导出与状态"));

    auto* saveBookmarkBtn = new QPushButton(QStringLiteral("保存当前书签"), bar);
    auto* gotoBookmarkBtn = new QPushButton(QStringLiteral("回到书签"), bar);
    auto* showUrlBtn = new QPushButton(QStringLiteral("生成状态查询串"), bar);
    auto* exportPngBtn = new QPushButton(QStringLiteral("导出 PNG"), bar);
    auto* exportPdfBtn = new QPushButton(QStringLiteral("导出 PDF"), bar);
    bar->addWidget(saveBookmarkBtn);
    bar->addWidget(gotoBookmarkBtn);
    bar->addWidget(showUrlBtn);
    bar->addWidget(exportPngBtn);
    bar->addWidget(exportPdfBtn);

    QObject::connect(saveBookmarkBtn, &QPushButton::clicked, leftMap, [leftMap, status]() {
        leftMap->addBookmark(QStringLiteral("home"));
        status->showMessage(QStringLiteral("已保存书签 \"home\""));
    });
    QObject::connect(gotoBookmarkBtn, &QPushButton::clicked, leftMap, [leftMap, status]() {
        if (!leftMap->gotoBookmark(QStringLiteral("home"))) {
            status->showMessage(QStringLiteral("尚未保存书签 \"home\""));
        }
    });
    QObject::connect(showUrlBtn, &QPushButton::clicked, leftMap, [leftMap, status]() {
        status->showMessage(QStringLiteral("状态参数: ") + leftMap->stateToUrlQuery());
    });

    QTemporaryDir tempDir;
    QObject::connect(exportPngBtn, &QPushButton::clicked, leftMap, [leftMap, status, &tempDir]() {
        const QString out = tempDir.filePath(QStringLiteral("maplite_export.png"));
        if (leftMap->exportImage(out, QSize(1280, 720), 1.0, true)) {
            status->showMessage(QStringLiteral("已导出 PNG: ") + out);
        } else {
            status->showMessage(QStringLiteral("PNG 导出失败"));
        }
    });
    QObject::connect(exportPdfBtn, &QPushButton::clicked, leftMap, [leftMap, status, &tempDir]() {
        const QString out = tempDir.filePath(QStringLiteral("maplite_export.pdf"));
        if (leftMap->exportPdf(out)) {
            status->showMessage(QStringLiteral("已导出 PDF: ") + out);
        } else {
            status->showMessage(QStringLiteral("PDF 导出失败"));
        }
    });

    status->showMessage(QStringLiteral("拖动任意一侧地图即可体验双视图联动"));
    window.show();
    return app.exec();
}
