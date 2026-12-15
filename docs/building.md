# Building Ore in Orbit

The top-level `Makefile` detects the host OS and includes the matching
per-platform makefile (`Makefile.macos` / `Makefile.linux` /
`Makefile.windows`), so a bare `make` works everywhere. Those only set the
platform's compiler, libraries and extra sources; the source lists and every
rule live in `Makefile.common`. `make test` builds and runs the headless
tests (one binary per `tests/test_*.cpp`).

macOS:

```sh
brew install cmake
git submodule update --init   # Dear ImGui, ImPlot
make && ./ore-in-orbit
```

On every platform, SDL3 and (on Linux and Windows) the C++ runtime are
linked statically, so the game needs no SDL installed and no compiler
runtime beside it: the first `make` downloads SDL3 and builds it from source
(`tools/build_sdl.sh`, a few minutes, hence cmake) into `deps/`, where it
stays across `make clean`. Every macOS build targets macOS 11 and later.

`make app` packages it as `build/Ore in Orbit.app`
(`tools/macos/make_app.sh`). Unlike a plain `make`, which is a lightly optimized
(`-O1`) build for debugging, the app is an `-O2` build (made separately in `build/release/`)
without the debug menu; `make app APP_DEV_TOOLS=1` keeps it in, for playtesting. With SDL
inside the binary, the bundle runs on any Apple Silicon Mac with macOS 11 or
later. The `macOS app` GitHub Actions workflow builds it on every push and
uploads it as `Ore-in-Orbit.dmg` (`make dmg` locally): download it from the
run's Artifacts, open it, and drag the app to Applications. It's ad-hoc signed, not notarized, so macOS blocks the first
launch: allow it in System Settings > Privacy & Security > Open Anyway.

Linux:

```sh
# Debian / Ubuntu (Makefile.linux lists Fedora's and Arch's packages):
sudo apt install build-essential pkg-config cmake ninja-build curl \
  libgl-dev libegl-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
  libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev \
  libwayland-dev libdecor-0-dev libasound2-dev libpulse-dev \
  libpipewire-0.3-dev libudev-dev libdbus-1-dev libibus-1.0-dev
git submodule update --init   # Dear ImGui, ImPlot
make && ./ore-in-orbit
```

SDL loads X11, Wayland and the audio systems at runtime, so the game links
none of them, but building SDL needs their headers (the `-dev` packages):
`tools/build_sdl.sh` stops if X11, Wayland, GL or an audio system would be
left out. The binary itself depends only on the C library and the GL driver.

On NixOS, run `nix-shell` first instead of installing the packages:
`shell.nix` provides the tools and headers to build SDL3, and the GL / X11 /
Wayland / audio libraries SDL loads at runtime.

Windows (MSYS2, from the "MSYS2 MinGW 64-bit" shell — not plain cmd):

```sh
pacman -S mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-make curl
git submodule update --init   # Dear ImGui, ImPlot
mingw32-make && ./ore-in-orbit.exe
```

The `.exe` needs only DLLs that come with Windows, so it runs on any PC as
a single file, with no MSYS2 DLLs beside it. It's a GUI program
(SDL's `-mwindows`): started from Explorer, it opens no console window.

Downloadable builds: on pushes to `main`, on version tags (`v*`) and on
demand, the `Windows build` and `Linux build` GitHub Actions workflows make
release builds (`-O2`, no debug menu, stripped) and upload them to the run's
Artifacts: `ore-in-orbit.exe`, and `ore-in-orbit-linux.tar.gz`
(`tar xzf ore-in-orbit-linux.tar.gz && ./ore-in-orbit`). The Linux one is
built in Valve's Steam Runtime 3 ("sniper") SDK container with its g++-14,
so it runs on distros with glibc 2.31 or later (Ubuntu 20.04, Debian 11 and
newer) and inside Steam's Linux runtime. The Windows `.exe` isn't code-signed,
so SmartScreen warns on first launch: More info > Run anyway.
