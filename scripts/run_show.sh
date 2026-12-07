#!/usr/bin/env bash
# Launches the whole show on the real hardware. This is the ONE place the launch command lives:
# "pixi run deploy" and "tools/dashboard/run_pi.sh --brain" both run it, so they start the
# machine exactly the same way.
#
# Usage: scripts/run_show.sh <teensy port> [name:=value ...]
#   e.g. scripts/run_show.sh /dev/serial/by-id/usb-Teensyduino_... start_scene:=big_problem

set -euo pipefail

cd "$(dirname "$0")/.."
export PATH="$HOME/.local/bin:$HOME/.pixi/bin:$PATH"
[ $# -ge 1 ] || { echo "Usage: $0 <teensy port> [name:=value ...]" >&2; exit 2; }
PORT="$1"
shift

# Started over SSH there is no desktop session: point mpv at the Pi's screen and sound (the
# Wayland and PipeWire sockets). From the Pi's own terminal these are already set.
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
if [ -z "${WAYLAND_DISPLAY:-}" ] && [ -S "$XDG_RUNTIME_DIR/wayland-0" ]; then
  export WAYLAND_DISPLAY=wayland-0
fi

# The USB audio adapter, through PipeWire, which mixes several sounds at once (a loop under a
# voice line). An ALSA plughw device lets only one mpv play at a time, so a second one fails.
# Look up another adapter's name with: mpv --audio-device=help
AUDIO_DEVICE="pulse/alsa_output.usb-Generic_AB13X_USB_Audio_20210726905926-00.analog-stereo"

# ROS setup does not work with 'set -u', so use a new shell.
exec pixi run --frozen bash -c \
  'source install/setup.bash && exec ros2 launch fun_bringup scenes.launch.xml "$@"' \
  launch use_sim:=false "port:=$PORT" "media_dir:=$PWD/clipped_footage" \
  "audio_device:=$AUDIO_DEVICE" "$@"
