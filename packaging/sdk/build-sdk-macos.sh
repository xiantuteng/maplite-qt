#!/usr/bin/env bash
# Build and package the MapLiteQt static SDK for macOS.
#
# Required environment:
#   QT_ROOT      Qt installation prefix
#   QT_VERSION   Qt version string for package naming (e.g. 5.15.2, 6.2.4, 6.8.3)
# Optional environment:
#   QT_MAJOR     Qt major version (5 or 6; inferred from QT_VERSION if omitted)
#   ARCH         arm64 or x86_64 (defaults to host arch)
#   VERSION      SDK version (defaults to CMakeLists.txt)
#   BUILD_DIR    CMake build directory
#   DIST_DIR     Output directory (default dist)
#   MACOS_DEPLOYMENT_TARGET  minimum macOS version (defaults to 15.0)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

VERSION="${VERSION:-$(sed -nE 's/^project\(MapLiteQt VERSION ([0-9A-Za-z._-]+).*/\1/p' CMakeLists.txt | head -1)}"
if [ -z "$VERSION" ]; then
    echo "Unable to determine project version from CMakeLists.txt" >&2
    exit 1
fi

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
if [ -z "${QT_VERSION:-}" ]; then
    echo "QT_VERSION must be set (e.g. 5.15.2, 6.8.3)" >&2
    exit 1
fi
QT_MAJOR="${QT_MAJOR:-${QT_VERSION%%.*}}"
DEPLOYMENT_TARGET="${MACOS_DEPLOYMENT_TARGET:-15.0}"

PKG_NAME="MapLiteQt-SDK-${VERSION}-macos-${ARCH}-qt${QT_VERSION}"
BUILD_DIR="${BUILD_DIR:-build-sdk-macos-${ARCH}-qt${QT_VERSION}}"
STAGE_DIR="${STAGE_DIR:-${BUILD_DIR}/install/${PKG_NAME}}"
DIST_DIR="${DIST_DIR:-dist}"

rm -rf "$STAGE_DIR"

# Qt 6's FindWrapOpenGL links the legacy AGL framework unconditionally. Pointing
# the cache entry at OpenGL keeps builds working on modern macOS SDKs and across
# architectures.
OPENGL_AGL_OVERRIDE="/System/Library/Frameworks/OpenGL.framework"

CMAKE_ARGS=(
    -S .
    -B "$BUILD_DIR"
    -G Ninja
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON
    -DMLQT_QT_VERSION="$QT_MAJOR"
    -DMLQT_BUILD_TESTS=OFF
    -DMLQT_BUILD_DEMO=OFF
    -DMLQT_BUILD_EXAMPLES=OFF
    -DMLQT_ENABLE_DRACO=OFF
    -DCMAKE_DISABLE_FIND_PACKAGE_GDAL=ON
    -DCMAKE_DISABLE_FIND_PACKAGE_assimp=ON
    -DCMAKE_DISABLE_FIND_PACKAGE_PROJ=ON
    -DCMAKE_PREFIX_PATH="$QT_ROOT"
    -DCMAKE_OSX_ARCHITECTURES="$ARCH"
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$DEPLOYMENT_TARGET"
    -DCMAKE_INSTALL_PREFIX="$STAGE_DIR"
    -DCMAKE_INSTALL_LIBDIR=lib
)
if [ "$QT_MAJOR" = "6" ]; then
    CMAKE_ARGS+=(-DWrapOpenGL_AGL="$OPENGL_AGL_OVERRIDE")
fi

echo "== Configuring ${PKG_NAME} =="
cmake "${CMAKE_ARGS[@]}"
cmake --build "$BUILD_DIR" --target MapLiteQt --parallel
cmake --install "$BUILD_DIR" --prefix "$STAGE_DIR"

cp README.md "$STAGE_DIR/README.md"
cat > "$STAGE_DIR/SDK_INFO.txt" <<INFO
Package: ${PKG_NAME}
Version: ${VERSION}
OS: macos
Arch: ${ARCH}
Qt: ${QT_VERSION}
MinOS: ${DEPLOYMENT_TARGET}
Compiler: $(c++ --version | head -1)
Commit: $(git rev-parse --short HEAD 2>/dev/null || echo unknown)
Built: $(date -u +%Y-%m-%dT%H:%M:%SZ)
INFO

mkdir -p "$DIST_DIR"
OUT="${DIST_DIR}/${PKG_NAME}.tar.gz"
rm -f "$OUT"
tar -C "$(dirname "$STAGE_DIR")" -czf "$OUT" "$(basename "$STAGE_DIR")"
echo "Created ${OUT}"
