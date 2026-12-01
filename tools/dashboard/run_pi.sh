#!/usr/bin/env bash
# Run this ON THE PI, in a terminal on its desktop. It builds the code, starts it on the
# real hardware with the test dashboard, and opens the page. Ctrl+C stops it.
#
#   tools/dashboard/run_pi.sh             teensy_node + clip_player (only the page sends commands)
#   tools/dashboard/run_pi.sh --brain     the whole stack, brain included
#   tools/dashboard/run_pi.sh --attach    only the dashboard (the stack is already running)
#
# Options:
#   --no-build   skip the build
#   --no-open    do not open the browser
#
# It does not update the code ("git pull") or upload Teensy firmware.

set -eo pipefail   # no "set -u": the ROS setup files do not work with it

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
URL="http://localhost:8765"
MODE=teensy
BUILD=1
OPEN=1

usage() { sed -n '2,/^$/s/^# \{0,1\}//p' "$0"; }
die() { echo "ERROR: $*" >&2; exit 1; }

for arg in "$@"; do
  case "$arg" in
    --brain) MODE=brain ;;
    --attach) MODE=attach; BUILD=0 ;;
    --no-build) BUILD=0 ;;
    --no-open) OPEN=0 ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown option: $arg (see --help)" ;;
  esac
done

cd "$REPO"
export PATH="$HOME/.local/bin:$HOME/.pixi/bin:$PATH"
command -v pixi >/dev/null || die "pixi was not found. Is this the Pi? (On a Mac use run_sim.sh.)"

dashboard_up() { (exec 3<>/dev/tcp/127.0.0.1/8765) 2>/dev/null; }

# ---------- check nothing is in the way ----------
if dashboard_up; then
  die "port 8765 is already in use. Is another dashboard still running?"
fi

TEENSY=""
if [ "$MODE" != attach ]; then
  if pgrep -f 'lib/fun_(hardware|core)/' >/dev/null; then
    die "robot nodes are already running. Stop them, or use --attach."
  fi
  for device in ${TEENSY_GLOB:-/dev/serial/by-id/usb-Teensyduino_*}; do
    if [ -e "$device" ]; then TEENSY="$device"; break; fi
  done
  [ -n "$TEENSY" ] || die "no Teensy found. Check the USB cable."
  if command -v fuser >/dev/null && fuser -s "$TEENSY"; then
    die "the Teensy port is in use. Close the other program (serial monitor?) first."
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
      -p use_sim:=false -p "port:=$TEENSY"
    start ros2 run fun_hardware clip_player_node --ros-args -r __node:=clip_player
    ;;
  brain)
    start ros2 launch fun_bringup scenes.launch.xml use_sim:=false "port:=$TEENSY"
    ;;
esac
start python3 "$HERE/server.py"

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

# If any one of them exits, stop the rest.
STATUS=0
wait -n "${PIDS[@]}" || STATUS=$?
echo "ERROR: one of the programs exited (status $STATUS). See the messages above." >&2
exit 1
