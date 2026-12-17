#!/usr/bin/env bash
# The colcon build behind `pixi run build` (extra arguments go to colcon build).
#
# While the show is playing (its clip player is running), a build here could take the CPU from
# the show's sound and make it choppy (seen: a -j4 build from an SSH session during the show).
# So then it builds like fun-autobuild.service does: at idle priority (SCHED_IDLE, nice 19, idle
# I/O), one package at a time with make -j2. With nothing playing it runs at full speed: the
# show's own build at a reset (pull_and_build.sh --show runs before the show starts), and
# `pixi run deploy` and tools/dashboard/run_pi.sh, which stop the show first.
set -euo pipefail
cd "$(dirname "$0")/.."
# "$@" before --cmake-args, which takes every argument after it
build=(colcon build --symlink-install "$@" --cmake-args -DCMAKE_BUILD_TYPE=Release)
if pgrep -f '^[^ ]*/lib/fun_hardware/clip_player_node( |$)' > /dev/null 2>&1; then
  echo "build.sh: the show is playing, so this builds at idle priority (slower)" >&2
  export MAKEFLAGS=-j2
  export COLCON_DEFAULTS_FILE="$PWD/scripts/service/autobuild-colcon-defaults.yaml"
  slow=(nice -n 19)
  command -v ionice > /dev/null && slow+=(ionice -c3)
  command -v chrt > /dev/null && slow+=(chrt --idle 0)
  exec "${slow[@]}" "${build[@]}"
fi
exec "${build[@]}"
