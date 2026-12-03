#!/bin/sh
# Start the button-LED dashboard on the Pi (needs sudo). Extra args pass through,
# e.g. ./run_dashboard.sh --pin D18      or, on a Mac with no LEDs:  ./run_dashboard.sh --sim
cd "$(dirname "$0")" || exit 1
if [ "$1" = "--sim" ] || [ "$(id -u)" = "0" ]; then exec python3 dashboard_server.py "$@"; fi
exec sudo python3 dashboard_server.py "$@"
