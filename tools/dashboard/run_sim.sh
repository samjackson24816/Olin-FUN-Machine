#!/usr/bin/env bash
# Mac (Docker): build the ROS code, start the stack in simulation, and serve the dashboard.
#
#   tools/dashboard/run_sim.sh                      the whole show, from the first scene
#   tools/dashboard/run_sim.sh --scene armed_button the show, starting at that scene
#   tools/dashboard/run_sim.sh --no-brain           only the fake Teensy (drive it by hand)
#
# Then open http://localhost:8765: the machine view. Click "Sound on" there to hear the clips.
# The page plays every clip (sound and video) and tells the brain when it ends, so the show
# keeps its real timing. Keep one tab open: each open tab plays the sound.
# The old component-by-component page is at http://localhost:8765/classic.
# Ctrl+C stops everything. DASHBOARD_PORT changes the port.
#
# Everything runs in one container, because ROS nodes in separate places may not find each
# other on a Mac. The dashboard and the clips are mounted read-only; no project files change.

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
PORT="${DASHBOARD_PORT:-8765}"

BRAIN=1
SCENE=""
while [ $# -gt 0 ]; do
  case "$1" in
    --brain) BRAIN=1 ;;  # the default; kept so older notes still work
    --no-brain) BRAIN=0 ;;
    --scene)
      [ $# -ge 2 ] || { echo "--scene needs a scene name, e.g. --scene armed_button" >&2; exit 2; }
      SCENE="$2"; shift ;;
    *) echo "Usage: $0 [--scene NAME] [--no-brain]" >&2; exit 2 ;;
  esac
  shift
done
[[ "$SCENE" =~ ^[a-z_]*$ ]] || { echo "Scene names are lowercase letters and _" >&2; exit 2; }

# Runs inside the container. The brain waits start_delay_sec, so the dashboard (which plays
# the clips) is up before the first clip.
INSIDE='
source /opt/ros/lyrical/setup.bash
cd /ws && colcon build || exit 1
source install/setup.bash
if [ "$BRAIN" = 1 ]; then
  ros2 launch fun_bringup scenes.launch.xml clip_player:=false start_delay_sec:=6.0 \
    ${SCENE:+start_scene:=$SCENE} &
else
  ros2 run fun_hardware teensy_node --ros-args -r __node:=teensy &
fi
exec python3 /ws/tools/dashboard/server.py --in-container --sim --media /ws/clipped_footage
'

cd "$ROOT/docker"
TTY_FLAG=()
[ -t 0 ] || TTY_FLAG=(-T)
exec docker compose --profile sim run --rm ${TTY_FLAG[@]+"${TTY_FLAG[@]}"} \
  -p "127.0.0.1:$PORT:8765" \
  -v "$HERE:/ws/tools/dashboard:ro" -v "$ROOT/clipped_footage:/ws/clipped_footage:ro" \
  -e "BRAIN=$BRAIN" -e "SCENE=$SCENE" \
  sim bash -c "$INSIDE"
