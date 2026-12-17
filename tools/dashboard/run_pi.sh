#!/usr/bin/env bash
# Run this ON THE PI, in a terminal on its desktop. It builds the code, starts it on the
# real hardware with the test dashboard, and opens the page. Ctrl+C stops it.
#
# Safe to run again at any time: it first stops any copy that is already running
# (old dashboard, robot nodes, anything holding the Teensy), then starts fresh.
#
#   tools/dashboard/run_pi.sh             teensy_node + clip_player + button LEDs (only the page sends commands)
#   tools/dashboard/run_pi.sh --brain     the whole stack, brain included
#   tools/dashboard/run_pi.sh --attach    only the dashboard (the stack is already running)
#
# Options:
#   --scene NAME first scene (with --brain), e.g. big_problem
#   --sim LIST   components to simulate from the start, e.g. hall_1,btn_5 (switch them on the page)
#   --camera     also run camera_node (who is near the machine; see the page's Camera panel),
#                e.g. to calibrate it. The show (--brain) always has the camera on
#   --no-build   skip the build
#   --open       open the page in a browser on the Pi's monitor (off by default: it would cover the
#                videos, and the page is normally viewed from another computer)
#   --host ADDR  listen on ADDR. Default 0.0.0.0 = every network the Pi is on, so open
#                http://<pi-ip>:8765 from your computer.
#   --local      listen on this computer only (use an SSH tunnel to reach it)
#                WARNING: anyone on that network can then drive the hardware, no password.
#
# It does not update the code ("git pull") or upload Teensy firmware.

set -eo pipefail   # no "set -u": the ROS setup files do not work with it

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
HOST=0.0.0.0
MODE=teensy
BUILD=1
OPEN=0
SCENE=
SIM=
CAMERA=0

usage() { sed -n '2,/^$/s/^# \{0,1\}//p' "$0"; }
die() { echo "ERROR: $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --brain) MODE=brain ;;
    --attach) MODE=attach; BUILD=0 ;;
    --scene) [ -n "${2:-}" ] || die "--scene needs a name"
             SCENE="$2"; shift ;;
    --sim) SIM="${2:-}"; shift ;;
    --camera) CAMERA=1 ;;
    --no-build) BUILD=0 ;;
    --open) OPEN=1 ;;
    --no-open) OPEN=0 ;;
    --local) HOST=127.0.0.1 ;;
    --host) [ -n "${2:-}" ] || die "--host needs an address, e.g. --host 0.0.0.0"
            HOST="$2"; shift ;;
    --host=*) HOST="${1#--host=}" ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown option: $1 (see --help)" ;;
  esac
  shift
done

# The address this script uses to reach the dashboard itself.
case "$HOST" in
  0.0.0.0|localhost) PROBE=127.0.0.1 ;;
  *) PROBE="$HOST" ;;
esac
URL="http://$PROBE:8765"
[ "$PROBE" = 127.0.0.1 ] && URL="http://localhost:8765"

cd "$REPO"
export PATH="$HOME/.local/bin:$HOME/.pixi/bin:$PATH"

# ROS (Fast DDS) over UDP only, no shared memory. matrix_node and button_led_node run as root
# (through sudo), the rest as pi: their shared-memory files in /dev/shm end up owned by root,
# which pi's nodes can neither open nor remove, and a half-made one left by a killed node makes
# every later node hang in rclcpp::init. sudo -E passes this on to the root nodes (the sudoers
# rule from setup_pi.sh has SETENV). Every node of the show must use the same setting.
export FASTDDS_BUILTIN_TRANSPORTS=UDPv4

# Started over SSH there is no desktop session: point the programs at the Pi's screen and sound
# (mpv needs the Wayland socket, and audio needs the user's PipeWire socket).
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
if [ -z "${WAYLAND_DISPLAY:-}" ] && [ -S "$XDG_RUNTIME_DIR/wayland-0" ]; then
  export WAYLAND_DISPLAY=wayland-0
fi
command -v pixi >/dev/null || die "pixi was not found. Is this the Pi? (On a Mac use run_sim.sh.)"

dashboard_up() { (exec 3<>"/dev/tcp/$PROBE/8765") 2>/dev/null; }

# ---------- stop anything left from before ----------
DASHBOARD_PATTERN='dashboard/server[.]py'
ROBOT_PATTERN='lib/fun_(hardware|core)/|ros2 launch fun_bringup|ros2 run fun_(hardware|core)'

# Ask the matching programs to quit, and force the ones that do not.
stop_old() {
  local pattern="$1" signal pids
  pids="$(pgrep -f "$pattern" || true)"
  [ -n "$pids" ] || return 0
  echo "== Stopping programs that were already running:"
  ps -o pid=,user=,args= -p "$(echo $pids | tr ' ' ',')" | cut -c1-150 || true
  for signal in INT TERM KILL; do
    pids="$(pgrep -f "$pattern" || true)"
    [ -n "$pids" ] || break
    kill -"$signal" $pids 2>/dev/null || true
    kill -CONT $pids 2>/dev/null || true   # wakes one that was paused with Ctrl+Z
    for _ in $(seq 1 30); do
      pgrep -f "$pattern" >/dev/null || break
      sleep 0.1
    done
  done
  sleep 2   # an old copy of this script finishes cleaning up; a service would restart them
  if pgrep -af "$pattern"; then
    die "the programs above could not be stopped, or something restarted them.
       They may belong to another user (try sudo kill) or to a service (systemctl)."
  fi
}

if [ "$MODE" != attach ] && systemctl --user is-active --quiet fun-show 2>/dev/null; then
  echo "== Stopping the fun-show service (start it again with: pixi run show-start)"
  systemctl --user stop fun-show
fi
if [ "$MODE" = attach ]; then
  stop_old "$DASHBOARD_PATTERN"   # --attach keeps the robot nodes running
else
  stop_old "$DASHBOARD_PATTERN|$ROBOT_PATTERN"
fi
if dashboard_up; then
  die "another program is using port 8765. Find it with: sudo ss -ltnp | grep 8765"
fi

# Options with an empty value are rejected by ROS, so they are only passed when set.
SIM_PARAM=()
SIM_ARG=()
if [ -n "$SIM" ]; then
  SIM_PARAM=(-p "sim_components:=$SIM")
  SIM_ARG=("sim_components:=$SIM")
fi

TEENSY=""
if [ "$MODE" != attach ]; then
  for device in ${TEENSY_GLOB:-/dev/serial/by-id/usb-Teensyduino_*}; do
    if [ -e "$device" ]; then TEENSY="$device"; break; fi
  done
  [ -n "$TEENSY" ] || die "no Teensy found. Check the USB cable."
  # Anything else holding the port, such as a serial monitor.
  if command -v fuser >/dev/null && fuser -s "$TEENSY"; then
    echo "== Closing the program that is using the Teensy port:"
    fuser -v "$TEENSY" || true
    fuser -s -k -TERM "$TEENSY" || true
    sleep 1
    if fuser -s "$TEENSY"; then fuser -s -k -KILL "$TEENSY" || true; sleep 1; fi
    if fuser -s "$TEENSY"; then die "the Teensy port is still in use."; fi
  fi
fi

# ---------- build and load ROS ----------
if [ "$BUILD" = 1 ]; then
  echo "== Building"
  pixi run --frozen build
fi
[ -f install/setup.bash ] || die "the code is not built yet. Run without --no-build."
HOOK="$(pixi shell-hook --frozen --shell bash)" || die "could not load the pixi environment."
eval "$HOOK"
source install/setup.bash

if [ "$MODE" != attach ]; then
  echo
  echo "This runs on REAL HARDWARE. The lever magnet may already be powered."
  if [ "$MODE" = brain ]; then echo "The brain will start driving outputs on its own."; fi
  read -r -p "Clear all moving parts, keep a way to cut 12 V within reach, then press Enter. "
fi

# ---------- start, and always clean up ----------
set -m   # each background program gets its own process group, so all of it can be stopped
PIDS=()
OPENER_PID=""
CLEANED=0

alive() {
  local pid
  for pid in "${PIDS[@]}"; do
    if kill -0 -- "-$pid" 2>/dev/null; then return 0; fi
  done
  return 1
}

cleanup() {
  [ "$CLEANED" = 0 ] || return 0
  CLEANED=1
  set +e
  trap '' INT TERM HUP PIPE
  echo
  echo "== Stopping"
  if [ -n "$OPENER_PID" ]; then kill -- "-$OPENER_PID" 2>/dev/null; fi
  local pid
  for pid in "${PIDS[@]}"; do kill -INT -- "-$pid" 2>/dev/null; done
  for _ in $(seq 1 50); do alive || break; sleep 0.1; done
  for pid in "${PIDS[@]}"; do kill -KILL -- "-$pid" 2>/dev/null; done
  if [ "$MODE" = attach ]; then
    echo "Dashboard stopped. The robot nodes were left running."
  else
    echo "Stopped. The hardware was NOT turned off: lights and the magnet may stay on."
    echo "Next time press STOP on the page before quitting, or cut 12 V."
  fi
}
trap cleanup EXIT
trap 'exit 0' INT TERM HUP   # exiting runs cleanup

start() {
  "$@" < /dev/null &
  PIDS+=("$!")
}

case "$MODE" in
  teensy)
    start ros2 run fun_hardware teensy_node --ros-args -r __node:=teensy \
      -p use_sim:=false -p "port:=$TEENSY" "${SIM_PARAM[@]}"
    start ros2 run fun_hardware clip_player_node --ros-args -r __node:=clip_player
    # Button NeoPixels on GPIO21. Needs root: the sudoers rule from `pixi run setup-pi`
    # allows exactly this path without a password.
    LED_NODE="$REPO/install/fun_hardware/lib/fun_hardware/button_led_node"
    if sudo -n -l "$LED_NODE" >/dev/null 2>&1; then
      start sudo -n -E "$LED_NODE" --ros-args -r __node:=button_leds \
        -p use_sim:=false -p num_leds:=4
    else
      echo "WARNING: button LEDs will NOT work: run 'pixi run setup-pi' once (sudo rule missing)." >&2
    fi
    if [ "$CAMERA" = 1 ]; then
      start nice -n 10 ros2 run fun_hardware camera_node --ros-args -r __node:=camera \
        --params-file "$REPO/install/fun_hardware/share/fun_hardware/config/camera.yaml"
    fi
    ;;
  brain)
    SCENE_ARG=()
    if [ -n "$SCENE" ]; then SCENE_ARG=("start_scene:=$SCENE"); fi
    # The same script "pixi run deploy" uses, so the machine starts exactly as it does without
    # the dashboard.
    start "$REPO/scripts/run_show.sh" "$TEENSY" "${SIM_ARG[@]}" "${SCENE_ARG[@]}"
    ;;
esac
start python3 "$HERE/server.py" --host "$HOST"

for _ in $(seq 1 100); do
  if dashboard_up; then break; fi
  sleep 0.2
done
dashboard_up || die "the dashboard did not start. See the messages above."

if [ "$OPEN" = 1 ]; then
  if command -v xdg-open >/dev/null; then
    # setsid keeps the browser open after this script stops. DISPLAY=:0 is the Pi's monitor.
    DISPLAY="${DISPLAY:-:0}" setsid -f xdg-open "$URL" < /dev/null > /dev/null 2>&1 ||
      echo "Could not open a browser. Open $URL yourself."
  else
    echo "Open $URL in the Pi's browser."
  fi
fi
echo "== Running. Dashboard: $URL   (Ctrl+C to stop)"
if [ "$HOST" != 127.0.0.1 ] && [ "$HOST" != localhost ]; then
  echo "== Open to the network. From another computer, open one of:"
  if [ "$HOST" = 0.0.0.0 ]; then
    for ip in $(hostname -I 2>/dev/null); do
      case "$ip" in *:*) ;; *) echo "     http://$ip:8765" ;; esac
    done
  else
    echo "     http://$HOST:8765"
  fi
  echo "   WARNING: anyone on that network can drive the hardware."
fi

# If any one of them exits, stop the rest.
STATUS=0
wait -n "${PIDS[@]}" || STATUS=$?
echo "ERROR: one of the programs exited (status $STATUS). See the messages above." >&2
exit 1
