<p align="center"><img src="assets/icon-256.png" width="128" alt="XVR Eye Desktop icon"></p>

<h1 align="center">XVR Eye Desktop</h1>

<p align="center">A native C++ / Qt 6 desktop client for XMEye / DVRIP network recorders (NVR/DVR), built for a guard desk:<br>many cameras on one screen, fast playback with a two-level timeline, one alarm list for all recorders.<br><b>Read-only</b> towards the recorder: it never changes a setting.</p>

<p align="center">Linux · Windows 10/11 · 16 languages · light / dark / automatic theme · AGPL-3.0</p>

> **About the pictures.** Every screenshot below was taken in the built-in **demo mode** (`--demo`): a fictitious recorder, fictitious names and addresses (`192.0.2.0/24`, reserved for documentation), and a **CRT-style test card** (colour bars, grey ramp, grid, moving marker) in place of camera video. No real camera, address or account appears anywhere. You can reproduce them with `scripts/take-screenshots.sh`.

![Live view, 2x2 grid](docs/screenshots/live-2x2.png)

Website source: `site/` (published by `.github/workflows/pages.yml` once GitHub Pages is enabled for the repository).

## Highlights

| | |
|---|---|
| **Live wall** | 1x1 / 2x2 / 3x3 / 4x4 grid with pages, automatic **tour**, drag and drop to arrange cameras, double-click for a full-size tile. Tiles use the sub stream (low load); the full-size tile switches to the main stream. H.264 and H.265. |
| **Playback** | Day map (blue = recorded, orange = motion), click/drag to seek, a **second zoomed bar** (1 h / 15 min / 5 min) that follows the position, wheel zoom around the pointer, previous / next recording and event, "Recent", speed 0.5x-11x, snapshots. |
| **Export** | Cut a clip to **MP4** straight from the recorder, with or without audio, no re-encoding, optional faster-than-real-time transfer. |
| **Alarms** | Motion / human-detection push events from every recorder in one list; the tile blinks red; double-click opens playback 5 s before the event. |
| **Recorder tab** | A read-only inspector: model and firmware, cameras with their main/sub stream settings, recording setup, disks, network, clock and region, accounts and groups (never passwords), raw tree with filter and JSON export. |
| **Many recorders** | Any number of recorders in one window; status dot per recorder; easy "+ Add recorder" with a connection test. |
| **Appearance** | Light, dark, or **automatic** (follows the system and switches live). 16 languages with flags, picked from the system locale. |

## Screenshots

### Playback with the zoomed timeline
![Playback](docs/screenshots/playback.png)

The top bar is the whole day (blue = recording, orange ticks = motion events); the bar below it is the zoomed window that follows the playhead. Keys: Space pause, Left/Right 10 s (Shift: 1 min), N / P next / previous event, Z / X zoom.

### Live wall, 3x3
![Live 3x3](docs/screenshots/live-3x3.png)

### Export a clip to MP4
<img src="docs/screenshots/export-dialog.png" width="420" alt="Export dialog">

### Recorder inspector (read-only)
| Overview | Cameras |
|---|---|
| ![Overview](docs/screenshots/recorder-overview.png) | ![Cameras](docs/screenshots/recorder-cameras.png) |
| **Storage** | **Accounts** |
| ![Storage](docs/screenshots/recorder-storage.png) | ![Accounts](docs/screenshots/recorder-accounts.png) |

![Advanced raw tree](docs/screenshots/recorder-advanced.png)

### Settings
| Recorders | Export | Startup |
|---|---|---|
| ![Recorders](docs/screenshots/settings-recorders.png) | ![Export](docs/screenshots/settings-export.png) | ![Startup](docs/screenshots/settings-startup.png) |

### Adding a recorder
<img src="docs/screenshots/add-recorder.png" width="560" alt="Add recorder">

### Themes and languages
| Light theme | Polish UI |
|---|---|
| ![Light](docs/screenshots/live-light.png) | ![Polish](docs/screenshots/live-polish.png) |

![Language menu with flags](docs/screenshots/languages.png)

![Playback, light theme](docs/screenshots/playback-light.png)

## Try it without a recorder

```
./xvr-eye-desktop-qt --demo
```

Demo mode never touches the network and never writes a configuration file.

## Languages
English, Español, Español (Latinoamérica), Português, Français, Deutsch, Italiano, 中文, 日本語, Polski, Українська, Български, Română, Suomi, Svenska, Norsk: automatic from the system locale, or Settings > Appearance / View > Language. The ImGui build offers English and Polish only (Latin font). Translations live in `i18n/<tag>.txt` (one line per line of `i18n/keys.txt`); run `python3 scripts/gen-i18n.py` to regenerate `src/i18n_data.cpp`. They are machine-written first drafts, corrections are welcome.

## Running the Qt package on a clean Linux

The package carries Qt and FFmpeg; the system supplies only the graphics/windowing base. On Debian/Ubuntu:

```
sudo apt install libopengl0 libegl1 libgl1 libfontconfig1 libdbus-1-3 libxkbcommon-x11-0 libx11-xcb1 \
  libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-render-util0 libxcb-shape0 libxcb-xkb1
```

Start it with `./xvr-eye-desktop-qt` (the launcher script), not with `bin-xvr-eye-desktop-qt`.

## Build (Linux)
```
sudo apt install g++ cmake ninja-build pkg-config libsdl2-dev libgl-dev libavcodec-dev libswscale-dev libavutil-dev
./scripts/build-linux.sh        # builds, runs the tests, writes dist/xvr-eye-desktop-linux-x86_64.tar.gz
./build/xvr-eye-desktop
```
The binary links the system SDL2 and FFmpeg shared libraries. Add a recorder with the **+** button (address, port 34567 by default, user, password).

Command line: `--demo` (fictitious recorder, test card), `--config-dir DIR`, `--scale F` (UI scale), `--grid N`, `--screenshot FILE --after SECONDS` (writes a PNG of the window and quits).

## Qt 6 front end (`xvr-eye-desktop-qt`)
A second front end with native Qt widgets (menus, dialogs, file chooser, docking panels, dark theme) on the same network, decoder and export core. Same features as the ImGui build: live grid 1x1-4x4 with drag and drop, tour, alarms, playback with the two-level timeline, MP4 export. The ImGui build stays as `xvr-eye-desktop`.
```
pip install aqtinstall                       # Qt without root
aqt install-qt linux desktop 6.8.3 linux_gcc_64
./scripts/build-linux-qt.sh                  # dist/xvr-eye-desktop-qt-linux-x86_64.tar.xz (bundles Qt and FFmpeg; needs only a GL/Wayland/X11 session from the system)
aqt install-qt windows desktop 6.8.3 win64_mingw
./scripts/build-windows-qt.sh                # dist/xvr-eye-desktop-qt-win64.zip (needs the FFmpeg download of build-windows.sh)
```
CMake options: `-DBUILD_QT=ON -DBUILD_IMGUI=OFF -DCMAKE_PREFIX_PATH=<Qt dir>`. Run with `./xvr-eye-desktop-qt`; the same command line options work (`--config-dir`, `--grid`, `--screenshot`, `--playback-at`, `--export`). Windows: tested under Wine only (full GUI with live view), not on a real Windows 10/11 yet.

## Settings and privacy
(The application was called "XMEye Desktop" before v0.2.0; an existing `xmeye-desktop` settings folder is still used if the new one does not exist.)

Stored in `~/.config/xvr-eye-desktop/config.json` (`%APPDATA%\xvr-eye-desktop` on Windows), **passwords in plain text** (file mode 0600). Snapshots go to `~/Pictures/xvr-eye-desktop/`.

## Licence and third-party code
AGPL-3.0 (see `LICENSE`). Qt 6 (LGPL-3.0, dynamically linked in the packages), FFmpeg (LGPL build, shared libraries), Dear ImGui (MIT), nlohmann/json (MIT), stb_image_write (public domain).

## Status
- Linux x86_64: built and tested against a real NVR (10 channels, H.265 sub streams, 10 simultaneous sessions, playback with backward and forward seeks, live alarms).
- Windows: the code is portable (Winsock branch, SDL2, OpenGL, FFmpeg, Dear ImGui) but has **not been built or run yet**.
- Not implemented: PTZ, two-way audio, audio playback, clip export, encrypted login (the plain login works on the tested NVR), sub-stream playback, recorder discovery.

## Layout
`src/net` DVRIP session, `src/video` frame parser and FFmpeg decoder, `src/workers` threads (live, playback, alarms, queries), `src/main.cpp` UI. Third-party code in `third_party/`: Dear ImGui (MIT), nlohmann/json (MIT), stb_image_write (public domain).
