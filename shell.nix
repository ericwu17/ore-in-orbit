{ pkgs ? import <nixpkgs> {} }:

let
  # What SDL3 dlopen()s at runtime (video, audio, input), plus GL. The game
  # builds SDL3 from source (tools/build_sdl.sh), which needs these same
  # libraries' headers, so they're build inputs too.
  runtimeLibs = with pkgs; [
    libGL
    libglvnd
    xorg.libX11
    xorg.libXext
    xorg.libXcursor
    xorg.libXi
    xorg.libXrandr
    xorg.libXfixes
    xorg.libXScrnSaver
    xorg.libXtst
    libxkbcommon
    wayland
    libdecor
    alsa-lib
    libpulseaudio
    pipewire
    udev
    dbus
  ];
in
pkgs.mkShell {
  nativeBuildInputs = with pkgs; [ pkg-config cmake ninja curl wayland-scanner ];

  buildInputs = runtimeLibs;

  # SDL dlopen()s these at runtime, so the linker's rpath doesn't cover them.
  shellHook = ''
    export LD_LIBRARY_PATH=${pkgs.lib.makeLibraryPath runtimeLibs}:$LD_LIBRARY_PATH
  '';
}
