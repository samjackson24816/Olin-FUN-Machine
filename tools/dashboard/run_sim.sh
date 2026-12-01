#!/usr/bin/env bash
# Mac (Docker): build the ROS code, start the stack in simulation, and serve the dashboard.
#
#   tools/dashboard/run_sim.sh            teensy_node + clip_player (the dashboard drives them)
#   tools/dashboard/run_sim.sh --brain    also run the brain (the full simulated stack)
#
# Then open http://localhost:8765. Ctrl+C stops everything. DASHBOARD_PORT changes the port.
#
# Everything runs in one container, because ROS nodes in separate places may not find each
# other on a Mac. The dashboard folder is mounted read-only; no project files are changed.

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
PORT="${DASHBOARD_PORT:-8765}"

case "${1:-}" in
  "") BRAIN=0 ;;
  --brain) BRAIN=1 ;;
  *) echo "Usage: $0 [--brain]" >&2; exit 2 ;;
esac

# Runs inside the container.
INSIDE='
source /opt/ros/lyrical/setup.bash
cd /ws && colcon build || exit 1
source install/setup.bash
if [ "$BRAIN" = 1 ]; then
  ros2 launch fun_bringup scenes.launch.xml &
else
  ros2 run fun_hardware teensy_node --ros-args -r __node:=teensy &
  ros2 run fun_hardware clip_player_node --ros-args -r __node:=clip_player &
fi
exec python3 /dashboard/server.py --in-container
'

cd "$HERE/../../docker"
TTY_FLAG=()
[ -t 0 ] || TTY_FLAG=(-T)
exec docker compose --profile sim run --rm ${TTY_FLAG[@]+"${TTY_FLAG[@]}"} \
  -p "127.0.0.1:$PORT:8765" -v "$HERE:/dashboard:ro" -e "BRAIN=$BRAIN" \
  sim bash -c "$INSIDE"
