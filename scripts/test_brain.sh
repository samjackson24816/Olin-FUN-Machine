#!/usr/bin/env bash
# End-to-end check: start the decision maker, "pull the lever", expect a voice line.
set -eo pipefail
source install/setup.bash
ros2 run fun_core decision_maker & BRAIN=$!
trap 'kill $BRAIN 2>/dev/null || true' EXIT
sleep 2
OUT=$(mktemp)
timeout 8 ros2 topic echo --once /voice_line_string std_msgs/msg/String > "$OUT" & ECHO=$!
sleep 2
ros2 topic pub --times 3 /big_lever_state std_msgs/msg/Bool "{data: true}" >/dev/null
wait $ECHO
grep -q press_the_button "$OUT" && echo "PASS: lever -> press_the_button" || { echo "FAIL"; cat "$OUT"; exit 1; }
