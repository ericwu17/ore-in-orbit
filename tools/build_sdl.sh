#!/bin/sh
# build_sdl.sh — build SDL3 from source as a static library.
#
# The game links SDL3 statically on every platform (the makefiles run this
# the first time it's needed), so the binary depends on no SDL library: on
# macOS only on its own frameworks, on Windows only on DLLs every Windows
# has, on Linux only on the C library and the GL driver. It also means every
# player runs the SDL version pinned here, the one the game was tested with.
#
# Usage: tools/build_sdl.sh PREFIX
# Installs PREFIX/include/SDL3/*.h, PREFIX/lib/libSDL3.a and
# PREFIX/lib/pkgconfig/sdl3.pc, whose "Libs:" line lists what SDL needs at
# link time (frameworks, system libraries).
#
# Needs cmake on every platform, and on Windows (MSYS2) ninja too. Per
# platform:
#   macOS    built for MACOSX_DEPLOYMENT_TARGET (default 11.0, the first
#            macOS on Apple Silicon), the target Makefile.macos compiles the
#            game for, so it runs on that macOS and later.
#   Linux    SDL loads X11, Wayland, ALSA, PulseAudio and PipeWire with
#            dlopen() at runtime, so the game links none of them; but their
#            development headers must be installed when SDL is built (see
#            Makefile.linux), or SDL quietly leaves that support out. This
#            script checks that the essential ones made it in.
#   Windows  from the MSYS2 MinGW 64-bit shell, with MinGW's cmake and ninja.

set -eu

SDL3_VERSION=3.4.20

PREFIX=${1:?usage: $0 PREFIX}

fail() { echo "build_sdl.sh: $*" >&2; exit 1; }

case "$(uname -s)" in
    Darwin)       platform=macos ;;
    Linux)        platform=linux ;;
    MINGW*|MSYS*) platform=windows ;;
    *)            fail "unsupported platform: $(uname -s)" ;;
esac

case $platform in
    macos)   cmake_hint="brew install cmake" ;;
    linux)   cmake_hint="see Makefile.linux" ;;
    windows) cmake_hint="pacman -S mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja" ;;
esac
command -v cmake >/dev/null || fail "needs cmake ($cmake_hint)"

# Ninja when it's there (faster); on Windows it's required: SDL's documented
# MinGW build uses it, and CMake's makefile generators trip over MSYS2's sh.
generator=
if command -v ninja >/dev/null; then
    generator="-G Ninja"
elif [ $platform = windows ]; then
    fail "needs ninja ($cmake_hint)"
fi

mkdir -p "$PREFIX"
PREFIX=$(cd "$PREFIX" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

# MinGW's cmake is a native Windows program: give it C:/... paths, not
# MSYS2's /c/... ones.
if [ $platform = windows ]; then
    PREFIX=$(cygpath -m "$PREFIX")
    WORK=$(cygpath -m "$WORK")
fi

platform_flags=
if [ $platform = macos ]; then
    export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-11.0}"
    platform_flags="-DCMAKE_OSX_DEPLOYMENT_TARGET=$MACOSX_DEPLOYMENT_TARGET"
fi

jobs=$(nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)

name="SDL3-$SDL3_VERSION"
src="$WORK/$name"
build="$src/build"
echo "==> $name, static ($platform) into $PREFIX"
curl -fsSL "https://github.com/libsdl-org/SDL/releases/download/release-$SDL3_VERSION/$name.tar.gz" | tar -xz -C "$WORK"
# Position-independent code: Linux toolchains build executables as PIE by
# default, and a static library linked into one must be PIC too (SDL's static
# library isn't, unless asked). Harmless elsewhere.
# shellcheck disable=SC2086  # $generator and $platform_flags split on purpose
cmake -S "$src" -B "$build" $generator $platform_flags \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON \
    -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF

# On Linux, fail now rather than ship a game that can't open a window or
# play a sound on some desktops: each of these needs its -dev package.
if [ $platform = linux ]; then
    config="$build/include-config-release/build_config/SDL_build_config.h"
    [ -f "$config" ] || fail "can't find SDL's build configuration ($config)"
    missing=
    for feature in SDL_VIDEO_DRIVER_X11 SDL_VIDEO_DRIVER_WAYLAND \
                   SDL_VIDEO_OPENGL_GLX SDL_VIDEO_OPENGL_EGL \
                   SDL_AUDIO_DRIVER_ALSA SDL_AUDIO_DRIVER_PULSEAUDIO SDL_AUDIO_DRIVER_PIPEWIRE; do
        grep -q "^#define $feature " "$config" || missing="$missing $feature"
    done
    [ -z "$missing" ] || fail "SDL would be built without:$missing
Install the development packages Makefile.linux lists, then run make again.
(CMake's output above says which libraries it looked for and didn't find.)"
fi

cmake --build "$build" --parallel "$jobs"
cmake --install "$build"
