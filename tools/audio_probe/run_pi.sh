#!/usr/bin/env bash
# Run this ON THE PI. It builds audio_probe and runs it on the Pi's speakers.
# This test does not use ROS, pixi or the Teensy, and it moves no hardware.
#
#   tools/audio_probe/run_pi.sh --list         list the output devices, then exit
#   tools/audio_probe/run_pi.sh                run every test on the default device
#   tools/audio_probe/run_pi.sh --device 2     use the device number shown by --list
#   tools/audio_probe/run_pi.sh --only 6       run one test (1-9)
#   tools/audio_probe/run_pi.sh --wav FILE     also play a real clip in test 2
#   tools/audio_probe/run_pi.sh --no-prompt    do not ask questions
#
# Every option goes straight to audio_probe. The first run downloads miniaudio.h (one
# header, about 4 MB) into tools/audio_probe/.build/, which git ignores.

set -eo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="$HERE/.build"
HEADER_URL="https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h"

die() { echo "ERROR: $*" >&2; exit 1; }

case "${1:-}" in -h|--help) sed -n '2,/^$/s/^# \{0,1\}//p' "$0"; exit 0 ;; esac

[ "$(uname -s)" = Linux ] || die "this is for the Pi. On a Mac use run_mac.sh."
CXX="$(command -v g++ || command -v c++ || true)"
[ -n "$CXX" ] || die "no C++ compiler. Install one with: sudo apt install build-essential"

mkdir -p "$BUILD"
if [ ! -f "$BUILD/miniaudio.h" ]; then
  echo "== Downloading miniaudio.h"
  command -v curl >/dev/null || die "curl was not found. Install it with: sudo apt install curl"
  curl -fL --output "$BUILD/miniaudio.h.part" "$HEADER_URL"
  mv "$BUILD/miniaudio.h.part" "$BUILD/miniaudio.h"
fi

echo "== Building"
"$CXX" -std=c++17 -O2 -I"$BUILD" "$HERE/audio_probe.cpp" -o "$BUILD/audio_probe" -ldl -lpthread -lm

echo "== Running (keep the speakers low at first)"
exec "$BUILD/audio_probe" "$@"
