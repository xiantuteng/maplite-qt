#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QString>
#include <QStringList>

// Resolves the runtime location of the bundled demo assets.
//
// Search order:
//   1. MAPLITE_ASSETS_DIR environment variable (explicit override)
//   2. AppImage: $APPDIR/usr/share/maplite-qt/assets
//   3. Portable / installed layout relative to the executable:
//        <app>/assets                     (Windows zip, portable tree)
//        <app>/../Resources/assets        (macOS .app bundle)
//        <app>/../assets                  (/opt/maplite-qt/bin -> /opt/maplite-qt/assets)
//        <app>/../share/maplite-qt/assets (AppDir usr/bin layout)
//   4. Compile-time source tree fallback (MLQT_ASSETS_DIR)
inline QString demoAssetRoot()
{
    static const QString root = []() {
        QStringList candidates;
        const QString env = QString::fromLocal8Bit(qgetenv("MAPLITE_ASSETS_DIR"));
        if (!env.isEmpty()) {
            candidates << env;
        }
        const QString appDir = QCoreApplication::applicationDirPath();
        const QString appImageDir = QString::fromLocal8Bit(qgetenv("APPDIR"));
        if (!appImageDir.isEmpty()) {
            candidates << appImageDir + QStringLiteral("/usr/share/maplite-qt/assets");
        }
        if (!appDir.isEmpty()) {
            candidates << appDir + QStringLiteral("/assets")
                       << appDir + QStringLiteral("/../Resources/assets")
                       << appDir + QStringLiteral("/../assets")
                       << appDir + QStringLiteral("/../share/maplite-qt/assets");
        }
        candidates << QStringLiteral(MLQT_ASSETS_DIR);

        for (const QString& candidate : candidates) {
            const QDir dir(QDir::cleanPath(candidate));
            if (dir.exists() && (dir.exists(QStringLiteral("vector"))
                                 || dir.exists(QStringLiteral("tiles"))
                                 || dir.exists(QStringLiteral("models")))) {
                return dir.absolutePath();
            }
        }
        return QStringLiteral(MLQT_ASSETS_DIR);
    }();
    return root;
}

inline QString demoAssetPath(const QString& relative)
{
    return QDir(demoAssetRoot()).filePath(relative);
}
