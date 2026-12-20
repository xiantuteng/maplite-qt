#!/usr/bin/env bash
# MapLiteQt full functional verification (Qt 5.15 + Qt 6).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

QT6_PREFIX="${QT6_PREFIX:-/opt/homebrew;/opt/homebrew/opt/qtbase;/opt/homebrew/opt/qttools}"
QT5_PREFIX="${QT5_PREFIX:-/opt/homebrew/opt/qt@5;/opt/homebrew}"

run_suite() {
  local name="$1"
  local ver="$2"
  local prefix="$3"
  local build="build-${name}"
  echo "==== Configure ${name} (Qt ${ver}) ===="
  cmake -S . -B "${build}" -G Ninja \
    -DMLQT_QT_VERSION="${ver}" \
    -DMLQT_BUILD_DEMO=ON \
    -DMLQT_BUILD_TESTS=ON \
    -DCMAKE_PREFIX_PATH="${prefix}"
  echo "==== Build ${name} ===="
  cmake --build "${build}"
  echo "==== CTest ${name} ===="
  ctest --test-dir "${build}" --output-on-failure
  test -x "${build}/demo-maplite-qt"
  echo "==== ${name} OK (demo binary present) ===="
}

run_suite qt6 6 "${QT6_PREFIX}"
run_suite qt5 5 "${QT5_PREFIX}"

echo
echo "All verification suites passed (Qt6 + Qt5, 10 tests each + demo)."
