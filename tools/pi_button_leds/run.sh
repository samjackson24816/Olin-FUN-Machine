#!/bin/sh
# Run the interactive button-LED console. Extra args pass through, e.g. ./run.sh --pin D18
cd "$(dirname "$0")" && exec sudo python3 led_console.py "$@"
