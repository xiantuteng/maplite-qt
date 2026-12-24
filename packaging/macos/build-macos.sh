#!/usr/bin/env bash
# Build and package the MapLiteQt demo as a self-contained macOS .app bundle.
#
# Required environment:
#   QT_ROOT     Qt installation prefix (contains bin/macdeployqt and lib/cmake/Qt6)
# Optional environment:
#   ARCH        arm64 or x86_64 (defaults to host architecture)
#   VERSION     package version (defaults to the version in CMakeLists.txt)
#   BUILD_DIR   build directory (defaults to build-macos-<arch>)
#   DIST_DIR    output directory (defaults to dist)
#   MACOS_DEPLOYMENT_TARGET  minimum macOS version (defaults to 15.0)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

ARCH="${ARCH:-$(uname -m)}"
case "$ARCH" in
    arm64|aarch64) ARCH="arm64" ;;
    x86_64|amd64) ARCH="x86_64" ;;
    *) echo "Unsupported macOS architecture: $ARCH" >&2; exit 1 ;;
esac

if [ -z "${QT_ROOT:-}" ]; then
    echo "QT_ROOT must point to the Qt installation prefix" >&2
    exit 1
fi

VERSION="${VERSION:-$(sed -nE 's/^project\(MapLiteQt VERSION ([0-9A-Za-z._-]+).*/\1/p' CMakeLists.txt | head -1)}"
BUILD_DIR="${BUILD_DIR:-build-macos-${ARCH}}"
DIST_DIR="${DIST_DIR:-dist}"
DEPLOYMENT_TARGET="${MACOS_DEPLOYMENT_TARGET:-15.0}"
QT_MAJOR="${MLQT_QT_VERSION:-6}"

MACDEPLOYQT="${MACDEPLOYQT:-}"
if [ -z "$MACDEPLOYQT" ]; then
    if [ -x "$QT_ROOT/bin/macdeployqt" ]; then
        MACDEPLOYQT="$QT_ROOT/bin/macdeployqt"
    elif command -v macdeployqt >/dev/null 2>&1; then
        MACDEPLOYQT="$(command -v macdeployqt)"
    else
        echo "macdeployqt not found under $QT_ROOT/bin or PATH" >&2
        exit 1
    fi
fi

PLUGIN_DIR="$QT_ROOT/plugins"
if [ ! -d "$PLUGIN_DIR" ] && [ -x "$QT_ROOT/bin/qmake" ]; then
    PLUGIN_DIR="$("$QT_ROOT/bin/qmake" -query QT_INSTALL_PLUGINS 2>/dev/null || true)"
fi

# Qt 6's FindWrapOpenGL links the legacy AGL framework unconditionally. AGL has
# no binary in recent SDKs and only ships x86_64 on some releases, which breaks
# cross-architecture builds. Pointing the cache entry at OpenGL keeps the
# relocatable -framework flag without requiring AGL.
OPENGL_AGL_OVERRIDE="/System/Library/Frameworks/OpenGL.framework"

cmake -S . -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DMLQT_QT_VERSION="$QT_MAJOR" \
    -DMLQT_BUILD_TESTS=OFF \
    -DMLQT_BUILD_DEMO=ON \
    -DMLQT_ENABLE_DRACO=OFF \
    -DCMAKE_DISABLE_FIND_PACKAGE_GDAL=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_assimp=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_PROJ=ON \
    -DMLQT_DEMO_MACOS_BUNDLE=ON \
    -DCMAKE_PREFIX_PATH="$QT_ROOT" \
    -DCMAKE_OSX_ARCHITECTURES="$ARCH" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$DEPLOYMENT_TARGET" \
    -DWrapOpenGL_AGL="$OPENGL_AGL_OVERRIDE"
cmake --build "$BUILD_DIR" --parallel

APP="$BUILD_DIR/demo-maplite-qt.app"
if [ ! -d "$APP" ]; then
    echo "Expected app bundle not found: $APP" >&2
    exit 1
fi

"$MACDEPLOYQT" "$APP" -always-overwrite

mkdir -p "$APP/Contents/Resources/assets"
cp -R assets/. "$APP/Contents/Resources/assets/"
cp packaging/icons/maplite-qt.icns "$APP/Contents/Resources/maplite-qt.icns"
cp README.md "$APP/Contents/Resources/README.md"

# Include the offscreen platform plugin so the bundle can be smoke-tested headlessly.
if [ -n "$PLUGIN_DIR" ] && [ -f "$PLUGIN_DIR/platforms/libqoffscreen.dylib" ]; then
    mkdir -p "$APP/Contents/PlugIns/platforms"
    cp -f "$PLUGIN_DIR/platforms/libqoffscreen.dylib" "$APP/Contents/PlugIns/platforms/"
fi

codesign --force --deep --sign - "$APP" >/dev/null

mkdir -p "$DIST_DIR"
OUT="$DIST_DIR/MapLiteQtDemo-${VERSION}-macos-${ARCH}.zip"
rm -f "$OUT"
ditto -c -k --sequesterRsrc --keepParent "$APP" "$OUT"
(
    cd "$DIST_DIR"
    shasum -a 256 "$(basename "$OUT")" > "$(basename "$OUT").sha256"
)
echo "Created $OUT"
