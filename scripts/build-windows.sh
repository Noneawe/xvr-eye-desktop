#!/bin/sh
# Cross-compile the Windows x64 version on Debian/Ubuntu with mingw-w64 (no Windows machine needed).
# Needs: g++-mingw-w64-x86-64-posix cmake ninja-build curl unzip zip. Downloads SDL2 (zlib licence) and an LGPL shared FFmpeg build once into ~/.cache.
set -e
cd "$(dirname "$0")/.."
DEPS="${XDG_CACHE_HOME:-$HOME/.cache}/xmeye-win-deps"
SDL_VER=2.32.10
FF_ZIP=ffmpeg-n8.1-latest-win64-lgpl-shared-8.1
mkdir -p "$DEPS"
if [ ! -d "$DEPS/sdl/SDL2-$SDL_VER" ]; then
  curl -fL -o "$DEPS/sdl.tar.gz" "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL2-devel-$SDL_VER-mingw.tar.gz"
  mkdir -p "$DEPS/sdl" && tar -xzf "$DEPS/sdl.tar.gz" -C "$DEPS/sdl" && rm "$DEPS/sdl.tar.gz"
fi
if [ ! -d "$DEPS/ff/$FF_ZIP" ]; then
  curl -fL -o "$DEPS/ff.zip" "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/$FF_ZIP.zip"
  mkdir -p "$DEPS/ff" && unzip -q -o "$DEPS/ff.zip" -d "$DEPS/ff" && rm "$DEPS/ff.zip"
fi
SDL="$DEPS/sdl/SDL2-$SDL_VER/x86_64-w64-mingw32"
FF="$DEPS/ff/$FF_ZIP"
cmake -S . -B build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake-mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DSDL2_ROOT="$SDL" -DFFMPEG_ROOT="$FF"
cmake --build build-win --target xvr-eye-desktop
OUT=dist/win/xvr-eye-desktop
rm -rf dist/win && mkdir -p "$OUT"
cp build-win/xvr-eye-desktop.exe README.md LICENSE "$OUT/"
cp "$FF"/bin/avcodec-*.dll "$FF"/bin/avformat-*.dll "$FF"/bin/avutil-*.dll "$FF"/bin/swscale-*.dll "$FF"/bin/swresample-*.dll "$SDL/bin/SDL2.dll" "$OUT/"
cp "$FF/LICENSE.txt" "$OUT/FFMPEG-LICENSE.txt"
WP=$(x86_64-w64-mingw32-g++-posix -print-file-name=libwinpthread-1.dll)
[ -f "$WP" ] || WP=/usr/x86_64-w64-mingw32/lib/libwinpthread-1.dll
cp "$WP" "$OUT/"
(cd dist/win && rm -f ../xvr-eye-desktop-win64.zip && zip -qr ../xvr-eye-desktop-win64.zip xvr-eye-desktop)
echo "dist/xvr-eye-desktop-win64.zip"
