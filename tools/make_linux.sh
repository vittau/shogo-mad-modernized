#!/bin/sh
# Pack the Linux build for a release: the program, the compiled game modules,
# SDL3 and the fonts, in a folder that runs from anywhere. No game source and
# no game data: players import their own copy of Shogo from Steam or GOG.
# Usage: tools/make_linux.sh BUILD_DIR SDL_PREFIX OUT.tar.gz
# Needs patchelf, and the Liberation fonts installed.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=$1
SDL=$2
OUT=$3
FONTS=${SHOGO_FONTS:-/usr/share/fonts/truetype/liberation}
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
APP=$STAGE/Shogo
mkdir -p "$APP/lib" "$APP/fonts" "$APP/licenses"

cp "$BUILD/shogo" "$BUILD/object.lto.so" "$BUILD/cshell.so" "$APP/"
cp -L "$SDL/lib/libSDL3.so.0" "$APP/lib/"
# DT_RPATH, not RUNPATH: our SDL3 goes before one in Steam's LD_LIBRARY_PATH.
patchelf --force-rpath --set-rpath '$ORIGIN/lib' "$APP/shogo"
cp "$FONTS"/LiberationSans-*.ttf "$FONTS"/LiberationSerif-*.ttf "$FONTS"/LiberationMono-*.ttf "$APP/fonts/"
cp /usr/share/doc/fonts-liberation/copyright "$APP/licenses/Liberation-fonts.txt"
cp "$SDL/share/licenses/SDL3/LICENSE.txt" "$APP/licenses/SDL3.txt"
cp "$ROOT/docs/linux.md" "$APP/README.md"
mkdir -p "$(dirname "$OUT")"
tar -C "$STAGE" --owner=0 --group=0 -czf "$OUT" Shogo
echo "$OUT"
