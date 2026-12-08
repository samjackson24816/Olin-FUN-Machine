#!/usr/bin/env bash
# EXPERIMENT: plays a near-silent noise bed forever on the USB audio adapter, so the output
# never carries pure digital silence. Tests whether the adapter (or an amp) mutes itself during
# silence and clips the start of the next sound.
#
#   scripts/keep_audio_awake.sh            run in the foreground (Ctrl+C stops it)
#   scripts/keep_audio_awake.sh -60        louder bed, in dBFS (default -70)
#
# Run it alongside scripts/run_show.sh. It mixes through PipeWire, so it does not block the show.

set -euo pipefail
LEVEL_DB="${1:--70}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
SINK="alsa_output.usb-Apple__Inc._USB-C_to_3.5mm_Headphone_Jack_Adapter_DWH621605GX2FN5AK-00.analog-stereo"

NOISE="$HOME/.cache/fun_keepawake_${LEVEL_DB}dB.wav"
if [ ! -f "$NOISE" ]; then
  mkdir -p "$(dirname "$NOISE")"
  # 10 s of pink noise, scaled so its RMS is LEVEL_DB dBFS. At this level the loop seam is inaudible.
  SRC="lavfi:anoisesrc=color=pink:sample_rate=48000:duration=10:amplitude=0.5:seed=1"
  MEAN=$(ffmpeg -hide_banner -f lavfi -i "${SRC#lavfi:}" -af volumedetect -f null - 2>&1 \
    | sed -n 's/.*mean_volume: \(-\?[0-9.]*\) dB/\1/p')
  GAIN=$(awk -v l="$LEVEL_DB" -v m="$MEAN" 'BEGIN{print l - m}')
  ffmpeg -v error -y -f lavfi -i "${SRC#lavfi:}" -af "volume=${GAIN}dB" \
    -ac 2 -ar 48000 -c:a pcm_s24le "$NOISE"
fi

echo "Keep-awake noise bed at ${LEVEL_DB} dBFS on the USB adapter. Ctrl+C to stop."
exec mpv --no-config --really-quiet --no-video --loop-file=inf --input-terminal=no \
  --audio-device="pulse/$SINK" "$NOISE"
