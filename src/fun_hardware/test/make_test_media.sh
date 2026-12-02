#!/usr/bin/env bash
# Makes the small media files that config/clips_test.yaml points to.
# Usage: make_test_media.sh [folder]   (default /tmp/fun_test_media; needs ffmpeg)
set -euo pipefail

OUT="${1:-/tmp/fun_test_media}"
mkdir -p "$OUT"
ff() { ffmpeg -loglevel error -y "$@"; }

ff -f lavfi -i "sine=frequency=440:duration=1" -c:a libmp3lame "$OUT/tone_1s.mp3"
ff -f lavfi -i "sine=frequency=330:duration=5" -c:a libmp3lame "$OUT/tone_5s.mp3"
ff -f lavfi -i "sine=frequency=220:duration=10" -c:a libmp3lame "$OUT/drone_a.mp3"
ff -f lavfi -i "sine=frequency=550:duration=10" -c:a libmp3lame "$OUT/drone_b.mp3"
# H.264 + AAC, the format to use for the real videos on the Pi.
ff -f lavfi -i "testsrc=size=640x360:rate=30:duration=2" \
   -f lavfi -i "sine=frequency=660:duration=2" \
   -c:v libx264 -pix_fmt yuv420p -c:a aac -shortest "$OUT/video_2s.mp4"

echo "Test media in $OUT:"
ls -l "$OUT"
