#!/bin/sh
# Regenerates docs/screenshots/*.png from the demo mode (fictitious recorder, test card instead of video): nothing private can appear in them.
# Needs a Wayland (or X11) session. Usage: scripts/take-screenshots.sh [path-to-xvr-eye-desktop-qt]
set -e
cd "$(dirname "$0")/.."
BIN="${1:-build-qt/xvr-eye-desktop-qt}"; OUT=docs/screenshots; mkdir -p "$OUT"
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
mkcfg() { mkdir -p "$TMP/$1"; printf '{"lang":"%s","settings":{"theme":"%s","startStream":"sub","exportDir":"/home/user/Videos/XVR-Eye","snapDir":"/home/user/Pictures/XVR-Eye"}}' "$2" "$3" > "$TMP/$1/config.json"; }
mkcfg en en dark; mkcfg pl pl dark; mkcfg light en light
run() { cfg="$1"; shift; "$BIN" --config-dir "$TMP/$cfg" --demo "$@" 2>/dev/null; }
AT="$(date -d '-20 minutes' '+%F %H:%M:%S')"
run en --grid 2 --screenshot "$OUT/live-2x2.png" --after 6
run en --grid 3 --screenshot "$OUT/live-3x3.png" --after 6
run en --tab 1 --seek "$AT@1" --zoom 1 --screenshot "$OUT/playback.png" --after 7
run en --tab 1 --seek "$AT@1" --show-export 3 --screenshot "$OUT/export-dialog.png" --after 5
run en --tab 2 --rec-page 0 --screenshot "$OUT/recorder-overview.png" --after 4
run en --tab 2 --rec-page 1 --screenshot "$OUT/recorder-cameras.png" --after 4
run en --tab 2 --rec-page 3 --screenshot "$OUT/recorder-storage.png" --after 4
run en --tab 2 --rec-page 6 --screenshot "$OUT/recorder-accounts.png" --after 4
run en --tab 2 --rec-page 7 --screenshot "$OUT/recorder-advanced.png" --after 4
run en --tab 3 --rec-page 0 --screenshot "$OUT/settings-startup.png" --after 3
run en --tab 3 --rec-page 1 --screenshot "$OUT/settings-recorders.png" --after 3
run en --tab 3 --rec-page 2 --screenshot "$OUT/settings-export.png" --after 3
run en --tab 3 --rec-page 6 --lang-popup --screenshot "$OUT/languages.png" --after 3
run en --show-add --screenshot "$OUT/add-recorder.png" --after 3
run light --grid 2 --screenshot "$OUT/live-light.png" --after 6
run light --tab 1 --seek "$AT@1" --zoom 1 --screenshot "$OUT/playback-light.png" --after 7
run pl --grid 2 --screenshot "$OUT/live-polish.png" --after 6
ls -la "$OUT"
