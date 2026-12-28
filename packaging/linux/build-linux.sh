#!/usr/bin/env bash
# Build and package the MapLiteQt demo for Linux (AppImage, DEB, RPM).
#
# Intended to run inside Debian 11 (bullseye, glibc 2.31) so the produced
# binaries run on Ubuntu 20.04 and newer. Requires Qt 5.15 development
# packages (qtbase5-dev), CMake, Ninja, dpkg-deb, rpmbuild and network access
# (to fetch linuxdeploy on first run).
#
# Environment overrides:
#   VERSION      package version (defaults to CMakeLists.txt)
#   BUILD_DIR    CMake build directory (default build-linux)
#   DIST_DIR     output directory (default dist)
#   WORK_DIR     staging directory (default build-linux-package)
#   QMAKE        path to qmake (auto-detected)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

VERSION="${VERSION:-$(sed -nE 's/^project\(MapLiteQt VERSION ([0-9A-Za-z._-]+).*/\1/p' CMakeLists.txt | head -1)}"
if [ -z "$VERSION" ]; then
    echo "Unable to determine project version from CMakeLists.txt" >&2
    exit 1
fi
BUILD_DIR="${BUILD_DIR:-build-linux}"
DIST_DIR="${DIST_DIR:-dist}"
WORK_DIR="${WORK_DIR:-build-linux-package}"
case "$WORK_DIR" in
    /*) ;;
    *) WORK_DIR="$ROOT/$WORK_DIR" ;;
esac
QT_MAJOR="${MLQT_QT_VERSION:-5}"

ARCH="$(uname -m)"
case "$ARCH" in
    x86_64|amd64)
        ARCH="x86_64"
        DEB_ARCH="amd64"
        RPM_ARCH="x86_64"
        ;;
    aarch64|arm64)
        ARCH="aarch64"
        DEB_ARCH="arm64"
        RPM_ARCH="aarch64"
        ;;
    *)
        echo "Unsupported Linux architecture: $ARCH" >&2
        exit 1
        ;;
esac

if [ -z "${QMAKE:-}" ]; then
    for candidate in \
        /usr/lib/qt5/bin/qmake \
        /usr/lib/x86_64-linux-gnu/qt5/bin/qmake \
        /usr/lib/aarch64-linux-gnu/qt5/bin/qmake \
        /usr/bin/qmake-qt5 \
        /usr/bin/qmake; do
        if [ -x "$candidate" ]; then
            QMAKE="$candidate"
            break
        fi
    done
fi
if [ -z "${QMAKE:-}" ]; then
    echo "qmake not found; set QMAKE or install qtbase5-dev" >&2
    exit 1
fi
export QMAKE

echo "== MapLiteQt demo ${VERSION} / linux-${ARCH} =="

# ---------------------------------------------------------------------------
# Build
# ---------------------------------------------------------------------------
cmake -S . -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DMLQT_QT_VERSION="$QT_MAJOR" \
    -DMLQT_BUILD_TESTS=OFF \
    -DMLQT_BUILD_DEMO=ON \
    -DMLQT_ENABLE_DRACO=OFF \
    -DCMAKE_DISABLE_FIND_PACKAGE_GDAL=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_assimp=ON \
    -DCMAKE_DISABLE_FIND_PACKAGE_PROJ=ON
cmake --build "$BUILD_DIR" --target demo-maplite-qt --parallel

# ---------------------------------------------------------------------------
# Fetch linuxdeploy tools
# ---------------------------------------------------------------------------
TOOLS_DIR="$WORK_DIR/tools"
LINUXDEPLOY_TAG="1-alpha-20251107-1"
PLUGIN_QT_TAG="1-alpha-20250213-1"
LINUXDEPLOY="$TOOLS_DIR/linuxdeploy"
PLUGIN_QT="$TOOLS_DIR/linuxdeploy-plugin-qt"
mkdir -p "$TOOLS_DIR"
if [ ! -x "$LINUXDEPLOY" ]; then
    echo "Downloading linuxdeploy (${ARCH}, ${LINUXDEPLOY_TAG})..."
    curl -fsSL --retry 3 -o "$LINUXDEPLOY" \
        "https://github.com/linuxdeploy/linuxdeploy/releases/download/${LINUXDEPLOY_TAG}/linuxdeploy-${ARCH}.AppImage"
    chmod +x "$LINUXDEPLOY"
fi
if [ ! -x "$PLUGIN_QT" ]; then
    echo "Downloading linuxdeploy-plugin-qt (${ARCH}, ${PLUGIN_QT_TAG})..."
    curl -fsSL --retry 3 -o "$PLUGIN_QT" \
        "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/${PLUGIN_QT_TAG}/linuxdeploy-plugin-qt-${ARCH}.AppImage"
    chmod +x "$PLUGIN_QT"
fi

# ---------------------------------------------------------------------------
# Stage AppDir
# ---------------------------------------------------------------------------
rm -rf "$WORK_DIR/AppDir"
APPDIR="$WORK_DIR/AppDir"
mkdir -p \
    "$APPDIR/usr/bin" \
    "$APPDIR/usr/share/maplite-qt/assets" \
    "$APPDIR/usr/share/applications" \
    "$APPDIR/usr/share/icons/hicolor/256x256/apps"
install -m 0755 "$BUILD_DIR/demo-maplite-qt" "$APPDIR/usr/bin/demo-maplite-qt"
cp -R assets/. "$APPDIR/usr/share/maplite-qt/assets/"
cp packaging/linux/maplite-qt.desktop "$APPDIR/usr/share/applications/maplite-qt.desktop"
cp packaging/icons/maplite-qt-256.png \
    "$APPDIR/usr/share/icons/hicolor/256x256/apps/maplite-qt.png"

export PATH="$TOOLS_DIR:$PATH"
export APPIMAGE_EXTRACT_AND_RUN=1

deploy_appdir() {
    "$LINUXDEPLOY" --appdir "$APPDIR" \
        --executable "$APPDIR/usr/bin/demo-maplite-qt" \
        --desktop-file "$APPDIR/usr/share/applications/maplite-qt.desktop" \
        --icon-file "$APPDIR/usr/share/icons/hicolor/256x256/apps/maplite-qt.png" \
        --plugin qt \
        "$@"
}

echo "== Deploying Qt runtime into AppDir =="
deploy_appdir

# Do NOT bundle libstdc++.so.6 or libgcc_s.so.1 from the Debian 11 build
# container: bundling older copies shadows the host C++ runtime on newer
# distributions (e.g. Ubuntu 24.04) and breaks Mesa DRI drivers (iris_dri /
# swrast_dri) with "Could not initialize GLX". Use the host runtime instead
# (already declared in DEB Depends / RPM Requires).
rm -f "$APPDIR/usr/lib/libstdc++.so.6"* "$APPDIR/usr/lib/libgcc_s.so.1"*

# Bundle OpenSSL 1.1 runtime libraries so Qt 5.15's QSslSocket works on
# newer distributions (e.g. Ubuntu 24.04) that only ship OpenSSL 3.0.
# Their .so.1.1 SONAME does not conflict with the host's .so.3 libraries.
MULTIARCH="$(dpkg-architecture -qDEB_HOST_MULTIARCH 2>/dev/null || echo "${ARCH}-linux-gnu")"
for ssl_lib in libssl.so.1.1 libcrypto.so.1.1; do
    src=""
    for candidate in "/usr/lib/${MULTIARCH}/${ssl_lib}" "/lib/${MULTIARCH}/${ssl_lib}"; do
        if [ -f "$candidate" ]; then
            src="$candidate"
            break
        fi
    done
    if [ -z "$src" ]; then
        src="$(ldconfig -p 2>/dev/null | awk -v name="$ssl_lib" '$1 == name {print $NF; exit}')"
    fi
    if [ -z "$src" ] || [ ! -f "$src" ]; then
        echo "Required OpenSSL 1.1 library not found: ${ssl_lib}" >&2
        exit 1
    fi
    mkdir -p "$APPDIR/usr/lib"
    cp -fL "$src" "$APPDIR/usr/lib/${ssl_lib}"
done

if [ ! -f "$APPDIR/usr/plugins/platforms/libqxcb.so" ]; then
    echo "linuxdeploy did not deploy the Qt xcb platform plugin" >&2
    find "$APPDIR" -maxdepth 4 -type f >&2
    exit 1
fi

# Re-run deployment so newly copied runtime libraries are processed and an
# AppImage is produced from the final AppDir.
rm -f "$WORK_DIR"/*.AppImage
(
    cd "$WORK_DIR"
    deploy_appdir --output appimage
)

GENERATED_APPIMAGE="$(find "$WORK_DIR" -maxdepth 1 -type f -name '*.AppImage' -print -quit)"
if [ -z "$GENERATED_APPIMAGE" ]; then
    echo "linuxdeploy did not produce an AppImage" >&2
    exit 1
fi
mkdir -p "$DIST_DIR"
APPIMAGE_OUT="$DIST_DIR/MapLiteQtDemo-${VERSION}-linux-${ARCH}.AppImage"
mv -f "$GENERATED_APPIMAGE" "$APPIMAGE_OUT"
chmod +x "$APPIMAGE_OUT"

# ---------------------------------------------------------------------------
# Stage a relocatable /opt layout shared by DEB and RPM
# ---------------------------------------------------------------------------
PKGROOT="$WORK_DIR/pkgroot"
rm -rf "$PKGROOT"
mkdir -p \
    "$PKGROOT/opt/maplite-qt/bin" \
    "$PKGROOT/opt/maplite-qt/lib" \
    "$PKGROOT/opt/maplite-qt/plugins" \
    "$PKGROOT/usr/bin" \
    "$PKGROOT/usr/share/applications" \
    "$PKGROOT/usr/share/icons/hicolor/256x256/apps"

install -m 0755 "$APPDIR/usr/bin/demo-maplite-qt" "$PKGROOT/opt/maplite-qt/bin/demo-maplite-qt"
cp -a "$APPDIR/usr/lib/." "$PKGROOT/opt/maplite-qt/lib/"
if [ -d "$APPDIR/usr/plugins" ]; then
    cp -a "$APPDIR/usr/plugins/." "$PKGROOT/opt/maplite-qt/plugins/"
fi
cp -a assets "$PKGROOT/opt/maplite-qt/assets"
cp README.md "$PKGROOT/opt/maplite-qt/README.md"
cat > "$PKGROOT/opt/maplite-qt/bin/qt.conf" <<'EOF'
[Paths]
Prefix=..
Plugins=plugins
Translations=translations
EOF
ln -s /opt/maplite-qt/bin/demo-maplite-qt "$PKGROOT/usr/bin/demo-maplite-qt"
cp packaging/linux/maplite-qt.desktop "$PKGROOT/usr/share/applications/maplite-qt.desktop"
cp packaging/icons/maplite-qt-256.png \
    "$PKGROOT/usr/share/icons/hicolor/256x256/apps/maplite-qt.png"

# ---------------------------------------------------------------------------
# DEB
# ---------------------------------------------------------------------------
DEB_ROOT="$WORK_DIR/debroot"
rm -rf "$DEB_ROOT"
mkdir -p "$DEB_ROOT/DEBIAN"
cp -a "$PKGROOT/opt" "$PKGROOT/usr" "$DEB_ROOT/"
INSTALLED_SIZE="$(du -sk "$DEB_ROOT/opt" "$DEB_ROOT/usr" | awk '{sum += $1} END {print sum}')"
cat > "$DEB_ROOT/DEBIAN/control" <<EOF
Package: maplite-qt-demo
Version: ${VERSION}
Section: utils
Priority: optional
Architecture: ${DEB_ARCH}
Maintainer: MapLiteQt Maintainers <noreply@github.com>
Installed-Size: ${INSTALLED_SIZE}
Depends: libc6 (>= 2.31), libstdc++6, libgcc-s1, libgl1, libegl1, libx11-6, libxext6, libxrender1, libxkbcommon0, libfontconfig1, libfreetype6, libdbus-1-3, libglib2.0-0
Description: MapLiteQt SDK demo application
 Interactive desktop demo for the MapLiteQt Qt/OpenGL mapping library.
EOF
chmod 0755 "$DEB_ROOT/DEBIAN"
DEB_OUT="$DIST_DIR/MapLiteQtDemo-${VERSION}-linux-${ARCH}.deb"
dpkg-deb --root-owner-group --build "$DEB_ROOT" "$DEB_OUT" >/dev/null

# ---------------------------------------------------------------------------
# RPM
# ---------------------------------------------------------------------------
RPM_TOP="$WORK_DIR/rpmbuild"
rm -rf "$RPM_TOP"
mkdir -p "$RPM_TOP/BUILD" "$RPM_TOP/RPMS" "$RPM_TOP/SOURCES" "$RPM_TOP/SPECS" "$RPM_TOP/SRPMS"
SPEC="$RPM_TOP/SPECS/maplite-qt-demo.spec"
cat > "$SPEC" <<EOF
%global debug_package %{nil}
%global __os_install_post %{nil}

Name: maplite-qt-demo
Version: ${VERSION}
Release: 1
Summary: MapLiteQt SDK demo application
License: Unspecified
URL: https://github.com/xiantuteng/maplite-qt
BuildArch: ${RPM_ARCH}
AutoReqProv: no

Requires: glibc >= 2.31
Requires: libstdc++
Requires: libgcc
Requires: libGL
Requires: libX11
Requires: libxkbcommon
Requires: fontconfig
Requires: freetype

%description
Interactive desktop demo for the MapLiteQt Qt/OpenGL mapping library.

%install
rm -rf %{buildroot}
mkdir -p %{buildroot}
cp -a "${PKGROOT}/opt" %{buildroot}/
cp -a "${PKGROOT}/usr" %{buildroot}/

%files
/opt/maplite-qt
/usr/bin/demo-maplite-qt
/usr/share/applications/maplite-qt.desktop
/usr/share/icons/hicolor/256x256/apps/maplite-qt.png

%changelog
* $(LC_ALL=C date '+%a %b %d %Y') MapLiteQt <noreply@github.com> - ${VERSION}-1
- Automated package build.
EOF

rpmbuild --define "_topdir $RPM_TOP" -bb "$SPEC" >/dev/null
GENERATED_RPM="$(find "$RPM_TOP/RPMS" -type f -name '*.rpm' -print -quit)"
if [ -z "$GENERATED_RPM" ]; then
    echo "rpmbuild did not produce an RPM" >&2
    exit 1
fi
RPM_OUT="$DIST_DIR/MapLiteQtDemo-${VERSION}-linux-${ARCH}.rpm"
cp -f "$GENERATED_RPM" "$RPM_OUT"

# ---------------------------------------------------------------------------
# Checksums
# ---------------------------------------------------------------------------
(
    cd "$DIST_DIR"
    sha256sum \
        "$(basename "$APPIMAGE_OUT")" \
        "$(basename "$DEB_OUT")" \
        "$(basename "$RPM_OUT")" \
        > "MapLiteQtDemo-${VERSION}-linux-${ARCH}.sha256"
)

echo "Created:"
ls -lh "$APPIMAGE_OUT" "$DEB_OUT" "$RPM_OUT"
