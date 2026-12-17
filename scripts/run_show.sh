#!/usr/bin/env bash
# Launches the whole show on the real hardware. This is the ONE place the launch command lives:
# "pixi run deploy" and "tools/dashboard/run_pi.sh --brain" both run it, so they start the
# machine exactly the same way.
#
# Usage: scripts/run_show.sh <teensy port> [name:=value ...]
#   e.g. scripts/run_show.sh /dev/serial/by-id/usb-Teensyduino_... start_scene:=big_problem
# The camera is on (camera_node tells the brain who is near the machine). CAMERA=0 in front of
# the command turns it off; the arrival button (button 3) then stands in for it.

set -euo pipefail

cd "$(dirname "$0")/.."
export PATH="$HOME/.local/bin:$HOME/.pixi/bin:$PATH"

# ROS (Fast DDS) over UDP only, no shared memory. matrix_node and button_led_node run as root
# (through sudo), the rest as pi: their shared-memory files in /dev/shm end up owned by root,
# which pi's nodes can neither open nor remove, and a half-made one left by a killed node makes
# every later node hang in rclcpp::init. sudo -E passes this on to the root nodes (the sudoers
# rule from setup_pi.sh has SETENV). Every node of the show must use the same setting.
export FASTDDS_BUILTIN_TRANSPORTS=UDPv4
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
source scripts/audio_sink.sh
AUDIO_DEVICE="pulse/$AUDIO_SINK"

# Keep USB audio outputs awake between clips. By default WirePlumber suspends an output 5 s after
# its last sound; waking the adapter takes 1-2 s and cuts off the start of the next clip.
# Installed for this user; WirePlumber restarts only when the file changed.
WP_RULE=51-usb-audio-no-suspend.conf
WP_DIR="$HOME/.config/wireplumber/wireplumber.conf.d"
if ! cmp -s "scripts/wireplumber/$WP_RULE" "$WP_DIR/$WP_RULE"; then
  echo "== Installing $WP_RULE (keeps USB audio awake) and restarting WirePlumber"
  mkdir -p "$WP_DIR"
  cp "scripts/wireplumber/$WP_RULE" "$WP_DIR/$WP_RULE"
  systemctl --user restart wireplumber || echo "WARNING: could not restart WirePlumber" >&2
  sleep 2
fi

# EXPERIMENT: a near-silent noise bed (-70 dBFS) under the whole show, so the USB adapter
# never sees pure silence; it may mute itself then and clip the start of the next clip.
# Turn off with KEEP_AUDIO_AWAKE=0. The watcher stops it when the show (this PID, after exec) ends;
# Ctrl+C and the dashboard's stop reach it directly, since it is in the show's process group.
if [ "${KEEP_AUDIO_AWAKE:-1}" != 0 ]; then
  echo "== Starting the keep-awake noise bed (KEEP_AUDIO_AWAKE=0 turns it off)"
  SHOW_PID=$$
  (
    scripts/keep_audio_awake.sh > /dev/null 2>&1 < /dev/null &
    NOISE_PID=$!
    while kill -0 "$SHOW_PID" 2>/dev/null && kill -0 "$NOISE_PID" 2>/dev/null; do sleep 1; done
    kill "$NOISE_PID" 2>/dev/null || true
  ) &
fi

CAMERA_ARG="camera:=true"
if [ "${CAMERA:-1}" = 0 ]; then CAMERA_ARG="camera:=false"; fi

# ROS setup does not work with 'set -u', so use a new shell.
exec pixi run --frozen bash -c \
  'source install/setup.bash && exec ros2 launch fun_bringup scenes.launch.xml "$@"' \
  launch use_sim:=false matrix_hw:=true "port:=$PORT" "media_dir:=$PWD/clipped_footage" \
  "audio_device:=$AUDIO_DEVICE" hwdec:=v4l2m2m-copy "$CAMERA_ARG" "$@"
