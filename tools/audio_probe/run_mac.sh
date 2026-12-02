#!/usr/bin/env bash
# Mac: build audio_probe and run it on the Mac's speakers. Same options as run_pi.sh.
# It checks the program itself, not the Pi's speakers, so it cannot tell you whether the
# Pi's 3.5 mm jack is good enough. No Docker or ROS is used.
#
#   tools/audio_probe/run_mac.sh [--list | --only N | --wav FILE | --no-prompt]
#
# The first run downloads miniaudio.h into tools/audio_probe/.build/ (ignored by git).

set -eo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="$HERE/.build"
HEADER_URL="https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h"

die() { echo "ERROR: $*" >&2; exit 1; }

case "${1:-}" in -h|--help) sed -n '2,/^$/s/^# \{0,1\}//p' "$0"; exit 0 ;; esac

[ "$(uname -s)" = Darwin ] || die "this is for the Mac. On the Pi use run_pi.sh."
command -v c++ >/dev/null || die "no C++ compiler. Install one with: xcode-select --install"

mkdir -p "$BUILD"
if [ ! -f "$BUILD/miniaudio.h" ]; then
  echo "== Downloading miniaudio.h"
  curl -fL --output "$BUILD/miniaudio.h.part" "$HEADER_URL"
  mv "$BUILD/miniaudio.h.part" "$BUILD/miniaudio.h"
fi

echo "== Building"
c++ -std=c++17 -O2 -I"$BUILD" "$HERE/audio_probe.cpp" -o "$BUILD/audio_probe" \
  -framework CoreAudio -framework AudioToolbox -framework CoreFoundation

echo "== Running"
exec "$BUILD/audio_probe" "$@"
