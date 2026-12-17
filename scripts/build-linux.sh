#!/bin/sh
# Build on Debian/Ubuntu. Needs: g++ cmake ninja-build pkg-config libsdl2-dev libgl-dev libavcodec-dev libswscale-dev libavutil-dev
set -e
cd "$(dirname "$0")/.."
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
mkdir -p dist/xvr-eye-desktop
cp build/xvr-eye-desktop README.md LICENSE dist/xvr-eye-desktop/
tar -C dist -czf dist/xvr-eye-desktop-linux-x86_64.tar.gz xvr-eye-desktop
echo "dist/xvr-eye-desktop-linux-x86_64.tar.gz"
