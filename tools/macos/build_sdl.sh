#!/bin/sh
# build_sdl.sh — build SDL3 from source as a static library for macOS.
#
# The macOS game links SDL3 statically (Makefile.macos runs this the first
# time it's needed), so neither the binary nor the app bundle depends on any
# SDL dylib: only on macOS's own frameworks. Built with
# MACOSX_DEPLOYMENT_TARGET (default 11.0, the first macOS on Apple Silicon),
# the same target Makefile.macos compiles the game for, so the result runs
# on that macOS and later.
#
# Usage: tools/macos/build_sdl.sh PREFIX     (needs cmake: brew install cmake)
# Installs PREFIX/include/SDL3/*.h, PREFIX/lib/libSDL3.a and
# PREFIX/lib/pkgconfig/sdl3.pc (whose Libs.private lists the frameworks
# SDL needs at link time).

set -eu

SDL3_VERSION=3.4.20

PREFIX=${1:?usage: $0 PREFIX}
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-11.0}"

command -v cmake >/dev/null || { echo "build_sdl.sh: needs cmake (brew install cmake)" >&2; exit 1; }

mkdir -p "$PREFIX"
PREFIX=$(cd "$PREFIX" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

name="SDL3-$SDL3_VERSION"
echo "==> $name, static (macOS $MACOSX_DEPLOYMENT_TARGET+) into $PREFIX"
curl -fsSL "https://github.com/libsdl-org/SDL/releases/download/release-$SDL3_VERSION/$name.tar.gz" | tar -xz -C "$WORK"
cmake -S "$WORK/$name" -B "$WORK/$name/build" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOSX_DEPLOYMENT_TARGET" \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
cmake --build "$WORK/$name/build" --parallel "$(sysctl -n hw.ncpu)"
cmake --install "$WORK/$name/build"
