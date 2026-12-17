#!/bin/sh
# Cross-compile the Qt 6 front end for Windows x64 on Linux. Needs mingw-w64 (g++-mingw-w64-x86-64-posix), cmake, ninja, zip,
# plus Qt 6.8 for MinGW (target) and for Linux (host tools: moc, rcc), both installable without root with aqtinstall:
#   pip install aqtinstall; aqt install-qt windows desktop 6.8.3 win64_mingw; aqt install-qt linux desktop 6.8.3 linux_gcc_64
# FFmpeg (LGPL shared, win64) is expected in ~/.cache/xmeye-win-deps; scripts/build-windows.sh downloads it.
set -e
cd "$(dirname "$0")/.."
QT_WIN="${QT_WIN:-$HOME/Qt/6.8.3/mingw_64}"; QT_HOST="${QT_HOST:-$HOME/Qt/6.8.3/gcc_64}"
FF="${FFMPEG_ROOT:-$HOME/.cache/xmeye-win-deps/ff/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1}"
export LD_LIBRARY_PATH="$QT_HOST/lib"
cmake -S . -B build-win-qt -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake-mingw-w64.cmake -DCMAKE_BUILD_TYPE=Release -DBUILD_IMGUI=OFF -DBUILD_QT=ON \
  -DFFMPEG_ROOT="$FF" -DCMAKE_PREFIX_PATH="$QT_WIN" -DQT_HOST_PATH="$QT_HOST" -DCMAKE_DISABLE_FIND_PACKAGE_WrapVulkanHeaders=ON
cmake --build build-win-qt --target xvr-eye-desktop-qt
GCC=$(dirname "$(x86_64-w64-mingw32-g++-posix -print-file-name=libstdc++-6.dll)")
OUT=dist/win-qt/xvr-eye-desktop-qt; rm -rf dist/win-qt; mkdir -p "$OUT/platforms" "$OUT/styles"
cp build-win-qt/xvr-eye-desktop-qt.exe README.md LICENSE "$OUT/"
cp "$QT_WIN"/bin/Qt6Core.dll "$QT_WIN"/bin/Qt6Gui.dll "$QT_WIN"/bin/Qt6Widgets.dll "$OUT/"
cp "$QT_WIN"/plugins/platforms/qwindows.dll "$OUT/platforms/"; cp "$QT_WIN"/plugins/styles/qmodernwindowsstyle.dll "$OUT/styles/"
cp "$FF"/bin/avcodec-*.dll "$FF"/bin/avformat-*.dll "$FF"/bin/avutil-*.dll "$FF"/bin/swscale-*.dll "$FF"/bin/swresample-*.dll "$OUT/"
cp "$FF/LICENSE.txt" "$OUT/FFMPEG-LICENSE.txt"
cp "$GCC/libstdc++-6.dll" "$GCC/libgcc_s_seh-1.dll" /usr/x86_64-w64-mingw32/lib/libwinpthread-1.dll "$OUT/"
(cd dist/win-qt && rm -f ../xvr-eye-desktop-qt-win64.zip && zip -qr ../xvr-eye-desktop-qt-win64.zip xvr-eye-desktop-qt)
ls -la dist/xvr-eye-desktop-qt-win64.zip
