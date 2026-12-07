#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds xombe 0.1.0 (its release archive) for the xombe codec plugin.
#
#   ./build-xombe.sh [<directory>]     (default: ./xombe-0.1.0)
#
# Then build the plugin with XOMBE=<directory>/install. Needs cmake 3.13 or
# later, a C compiler, tar with xz, curl or wget, and sha256sum (Linux) or
# shasum (macOS, BSD).
#
# A newer xombe: set VER and SUM (the line of xombe-<VER>.tar.xz in the
# release's SHA256SUMS), build, run make check, and read the changes of its
# CHANGELOG.md against the plugin (frame format, encoder delay).
set -e

VER=0.1.0
SUM=16eaf0e3ae90d6a68d9b0864aed0c81ae9f9285921b1f2a14fa78eeece4e4247
DIR=${1:-xombe-$VER}
URL=https://github.com/x0rro/xombe/releases/download/v$VER/xombe-$VER.tar.xz

JOBS=${JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)}

if [ -f "$DIR/install/include/xombe.h" ] && [ -f "$DIR/install/lib/libxombe.a" ]; then
	echo "$DIR: built already"
	exit 0
fi

need() {
	command -v "$1" >/dev/null || { echo "xombe: $1 is missing${2:+ ($2)}" >&2; exit 1; }
}
need cmake
need tar
need xz "package xz-utils"
command -v curl >/dev/null || need wget "or curl"
if command -v sha256sum >/dev/null; then
	SHA256="sha256sum"
else
	need shasum "or sha256sum"
	SHA256="shasum -a 256"
fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
trap 'exit 1' HUP INT TERM
if command -v curl >/dev/null; then
	curl -fsSL -o "$TMP/xombe.tar.xz" "$URL"
else
	wget -q -O "$TMP/xombe.tar.xz" "$URL"
fi
echo "$SUM  $TMP/xombe.tar.xz" | $SHA256 -c - >/dev/null || { echo "xombe: checksum mismatch" >&2; exit 1; }
mkdir -p "$DIR/src"
xz -dc "$TMP/xombe.tar.xz" | tar xf - -C "$DIR/src" --strip-components=1

# the library only (static, position independent for the plugin), float kernels
cmake -S "$DIR/src" -B "$DIR/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$(cd "$DIR" && pwd)/install" \
	-DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF \
	-DXOMBE_BUILD_TOOLS=OFF -DXOMBE_BUILD_TESTS=OFF -DXOMBE_INSTALL=ON -DXOMBE_KERNELS=float >/dev/null
cmake --build "$DIR/build" -j"$JOBS"
cmake --install "$DIR/build" >/dev/null
# its license goes with the plugin (tcd's Docker image copies */install/share/doc/)
mkdir -p "$DIR/install/share/doc/xombe"
cp "$DIR/src/LICENSE" "$DIR/install/share/doc/xombe/"
echo "xombe $VER in $DIR/install"
