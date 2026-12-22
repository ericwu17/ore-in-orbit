#!/bin/sh
# tools/balance/build.sh — builds the balance tools (tables, groundtruth,
# model) against the game's headless simulation, into build-balance/
# (never the game's own build dirs).
#
#   tools/balance/build.sh                  # build-balance/base/bin/*
#   tools/balance/build.sh NAME PATCH...    # a variant, for sweeps
#
# A variant copies src/sim into build-balance/NAME/src/sim and applies each
# PATCH, "path/under/src/sim:perl-substitution", e.g.
#   tools/balance/build.sh field6 'reserves.h:s/kFieldReserveFactor = 4;/kFieldReserveFactor = 6;/'
# A patch that changes nothing is an error (the game's code moved on: fix
# the pattern), so a sweep never silently measures the unpatched game.
set -e
cd "$(dirname "$0")/../.."
NAME=${1:-base}
[ $# -gt 0 ] && shift
OUT=build-balance/$NAME
JOBS=$(nproc 2>/dev/null || echo 4)
if [ "$NAME" = base ] && [ $# -eq 0 ]; then
    SRC=.
else
    SRC=$OUT/tree
    mkdir -p "$SRC/src"
    rm -rf "$SRC/src/sim.new"
    cp -r src/sim "$SRC/src/sim.new"
    for p in "$@"; do
        file=${p%%:*}
        expr=${p#*:}
        target="$SRC/src/sim.new/$file"
        [ -f "$target" ] || { echo "build.sh: no file src/sim/$file" >&2; exit 1; }
        cp "$target" "$target.orig"
        perl -0pi -e "$expr" "$target"
        if cmp -s "$target" "$target.orig"; then
            echo "build.sh: patch changed nothing: $p" >&2
            exit 1
        fi
        rm "$target.orig"
    done
    # Keep unchanged files' timestamps, so only what a patch touched rebuilds.
    mkdir -p "$SRC/src/sim"
    for f in "$SRC/src/sim.new"/*; do
        b=$(basename "$f")
        cmp -s "$f" "$SRC/src/sim/$b" 2>/dev/null || cp "$f" "$SRC/src/sim/$b"
    done
    rm -rf "$SRC/src/sim.new"
fi
make -s -f tools/balance/Makefile SRC="$SRC" OUT="$OUT" -j"$JOBS"
echo "built $OUT/bin/{tables,groundtruth,model}"
