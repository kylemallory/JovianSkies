#!/bin/sh
# Builds a release AppImage in dist/.
#   tools/make_appimage.sh [path-to-linuxdeploy-tools-dir]
# The tools dir must contain linuxdeploy-x86_64.AppImage and linuxdeploy-plugin-qt-x86_64.AppImage
# (from github.com/linuxdeploy). The AppImage runs on Linux systems with a glibc at least as new as
# the build machine's; build on an older distro (or in a container) for wider compatibility.
set -eu
cd "$(dirname "$0")/.."
TOOLS="${1:-${LINUXDEPLOY_DIR:-$HOME/.local/share/linuxdeploy}}"
[ -x "$TOOLS/linuxdeploy-x86_64.AppImage" ] || { echo "linuxdeploy not found in $TOOLS"; exit 1; }
QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake)}"
export QMAKE
export PATH="$TOOLS:$PATH"
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-release
ctest --test-dir build-release --output-on-failure
rm -rf build-release/AppDir
DESTDIR="$PWD/build-release/AppDir" cmake --install build-release
mkdir -p dist
VERSION="$(git describe --always --dirty 2>/dev/null || echo dev)"
export VERSION LINUXDEPLOY_OUTPUT_VERSION="$VERSION"
export APPIMAGE_EXTRACT_AND_RUN=1
cd dist
"$TOOLS/linuxdeploy-x86_64.AppImage" --appdir ../build-release/AppDir \
    --desktop-file ../packaging/skies-of-jupiter.desktop --icon-file ../packaging/skies-of-jupiter.png \
    --plugin qt --output appimage
ls -la "$PWD"/*.AppImage
