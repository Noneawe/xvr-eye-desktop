#!/bin/sh
# Build the Qt 6 front end on Linux and bundle the Qt libraries it needs, so the package also runs on distributions with an older Qt.
# QT_DIR: a Qt 6.x install (default ~/Qt/6.8.3/gcc_64, installable without root with: pip install aqtinstall; aqt install-qt linux desktop 6.8.3 linux_gcc_64).
set -e
cd "$(dirname "$0")/.."
QT_DIR="${QT_DIR:-$HOME/Qt/6.8.3/gcc_64}"
# FFmpeg: a self-contained LGPL shared build (BtbN) is used, so the package does not depend on the FFmpeg version of the distribution.
DEPS="${DEPS:-$HOME/.cache/xmeye-win-deps}"; FFN=ffmpeg-n8.1-latest-linux64-lgpl-shared-8.1
if [ ! -d "$DEPS/ffl/$FFN" ]; then mkdir -p "$DEPS/ffl"; curl -fL -o "$DEPS/ffl/ff.tar.xz" "https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/$FFN.tar.xz"; tar -C "$DEPS/ffl" -xf "$DEPS/ffl/ff.tar.xz"; fi
FF="$DEPS/ffl/$FFN"; mkdir -p "$FF/pc"; for f in "$FF"/lib/pkgconfig/*.pc; do sed "s#^prefix=.*#prefix=$FF#" "$f" > "$FF/pc/$(basename "$f")"; done
export PKG_CONFIG_PATH="$FF/pc"
rm -rf build-qt
cmake -S . -B build-qt -G Ninja -DBUILD_IMGUI=OFF -DBUILD_QT=ON -DCMAKE_PREFIX_PATH="$QT_DIR" -DCMAKE_BUILD_TYPE=Release
cmake --build build-qt
ctest --test-dir build-qt --output-on-failure
OUT=dist/xvr-eye-desktop-qt; rm -rf "$OUT"; mkdir -p "$OUT/lib" "$OUT/plugins/platforms" "$OUT/plugins/imageformats"
cp build-qt/xvr-eye-desktop-qt "$OUT/bin-xvr-eye-desktop-qt"
for l in avcodec avformat avutil swscale swresample; do s=$(ls "$FF"/lib/lib$l.so.* | grep -E "\.so\.[0-9]+$"); cp -L "$s" "$OUT/lib/"; strip --strip-unneeded "$OUT/lib/$(basename "$s")"; done
cp "$FF/LICENSE.txt" "$OUT/FFMPEG-LICENSE.txt" 2>/dev/null || true
for l in Core Gui Widgets DBus XcbQpa WaylandClient WaylandEglClientHwIntegration OpenGL; do cp -L "$QT_DIR"/lib/libQt6$l.so.6 "$OUT/lib/" 2>/dev/null || true; done
for i in data i18n uc; do cp -L "$QT_DIR"/lib/libicu$i.so.73 "$OUT/lib/" 2>/dev/null || true; done
cp "$QT_DIR"/plugins/platforms/libqxcb.so "$QT_DIR"/plugins/platforms/libqwayland-*.so "$OUT/plugins/platforms/" 2>/dev/null || true
cp -r "$QT_DIR"/plugins/wayland-* "$QT_DIR"/plugins/platformthemes "$QT_DIR"/plugins/xcbglintegrations "$OUT/plugins/" 2>/dev/null || true
cat > "$OUT/xvr-eye-desktop-qt" <<'SH'
#!/bin/sh
D="$(dirname "$(readlink -f "$0")")"
export LD_LIBRARY_PATH="$D/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" QT_PLUGIN_PATH="$D/plugins"
exec "$D/bin-xvr-eye-desktop-qt" "$@"
SH
chmod +x "$OUT/xvr-eye-desktop-qt"; cp README.md LICENSE "$OUT/"
cp assets/icon-512.png "$OUT/xvr-eye-desktop-qt.png"; cp assets/icon.svg "$OUT/xvr-eye-desktop-qt.svg"
cat > "$OUT/install-launcher.sh" <<'SH'
#!/bin/sh
# Adds XVR Eye Desktop to the application menu of the current user (icon + .desktop entry). Remove with: ./install-launcher.sh --remove
D="$(dirname "$(readlink -f "$0")")"; A="${XDG_DATA_HOME:-$HOME/.local/share}"
if [ "$1" = "--remove" ]; then rm -f "$A/applications/xvr-eye-desktop-qt.desktop" "$A/icons/hicolor/512x512/apps/xvr-eye-desktop-qt.png" "$A/icons/hicolor/scalable/apps/xvr-eye-desktop-qt.svg"; exit 0; fi
mkdir -p "$A/applications" "$A/icons/hicolor/512x512/apps" "$A/icons/hicolor/scalable/apps"
cp "$D/xvr-eye-desktop-qt.png" "$A/icons/hicolor/512x512/apps/xvr-eye-desktop-qt.png"; cp "$D/xvr-eye-desktop-qt.svg" "$A/icons/hicolor/scalable/apps/xvr-eye-desktop-qt.svg"
printf '[Desktop Entry]\nType=Application\nName=XVR Eye Desktop\nComment=Client for NVR/DVR recorders (DVRIP / XMEye)\nExec=%s\nIcon=xvr-eye-desktop-qt\nTerminal=false\nCategories=AudioVideo;Video;Security;\nStartupWMClass=xvr-eye-desktop-qt\n' "$D/xvr-eye-desktop-qt" > "$A/applications/xvr-eye-desktop-qt.desktop"
update-desktop-database "$A/applications" 2>/dev/null || true; echo "Installed: $A/applications/xvr-eye-desktop-qt.desktop"
SH
chmod +x "$OUT/install-launcher.sh"
tar -C dist -cJf dist/xvr-eye-desktop-qt-linux-x86_64.tar.xz xvr-eye-desktop-qt
ls -la dist/xvr-eye-desktop-qt-linux-x86_64.tar.xz
