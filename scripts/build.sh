#!/usr/bin/env bash
# The colcon build behind `pixi run build` (extra arguments go to colcon build).
#
# While the show is playing (scripts/show_playing.sh), a build here could take the CPU from the
# show's sound and make it choppy (seen: a -j4 build from an SSH session during the show). So
# then it builds throttled: at idle priority (SCHED_IDLE, nice 19, idle I/O), one package at a
# time with make -j2. With nothing playing it runs at full speed: the show's own build at a reset
# (pull_and_build.sh --show runs before the show starts), `pixi run deploy` and
# tools/dashboard/run_pi.sh, which stop the show first, and background builds while the show is
# stopped.
#
# FUN_BUILD_THROTTLE=1 or 0 decides instead (scripts/pull_and_build.sh sets it, so the mode it
# records for a waiting show is the mode the build really runs in).
set -euo pipefail
cd "$(dirname "$0")/.."
# shellcheck source=scripts/show_playing.sh
source scripts/show_playing.sh
# "$@" before --cmake-args, which takes every argument after it
build=(colcon build --symlink-install "$@" --cmake-args -DCMAKE_BUILD_TYPE=Release)
throttle="${FUN_BUILD_THROTTLE:-}"
if [ -z "$throttle" ]; then
  if show_playing; then throttle=1; else throttle=0; fi
fi
if [ "$throttle" = 1 ]; then
  echo "build.sh: the show is playing, so this builds at idle priority (slower)" >&2
  export MAKEFLAGS=-j2
  export COLCON_DEFAULTS_FILE="$PWD/scripts/service/autobuild-colcon-defaults.yaml"
  slow=(nice -n 19)
  command -v ionice > /dev/null && slow+=(ionice -c3)
  command -v chrt > /dev/null && slow+=(chrt --idle 0)
  exec "${slow[@]}" "${build[@]}"
fi
exec "${build[@]}"
