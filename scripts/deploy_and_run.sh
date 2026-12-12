#!/usr/bin/env bash


# Build, flash the Teensy, and run on real hardware.
# Usage: pixi run deploy [--no-upload] [name:=value ...]
# Ctrl+C does not turn off the hardware. Cut 12 V for that.


# TEST SCRIPT: make sure to look over this draft later


set -euo pipefail

cd "$(dirname "$0")/.."
export PATH="$HOME/.local/bin:$HOME/.pixi/bin:$PATH"
FQBN="teensy:avr:teensy41"
SKETCH="firmware/teensy"
BUILD_DIR="$PWD/build/teensy_firmware"

UPLOAD=1
LAUNCH_ARGS=()
for arg in "$@"; do
  case "$arg" in
    --no-upload) UPLOAD=0 ;;
    *:=*) LAUNCH_ARGS+=("$arg") ;;
    *) echo "Unknown argument: $arg" >&2; exit 2 ;;
  esac
done

die() { echo "ERROR: $*" >&2; exit 1; }
pause() { read -r -p "$1 Then press Enter. "; }

find_port() {
  local ports=(/dev/serial/by-id/usb-Teensyduino_*)
  [ -e "${ports[0]}" ] && echo "${ports[0]}"
}

# The show service (pixi run install-services) would fight this over the Teensy: stop it.
if systemctl --user is-active --quiet fun-show 2>/dev/null; then
  echo "== Stopping the fun-show service (start it again with: pixi run show-start)"
  systemctl --user stop fun-show
fi

PORT="$(find_port)" || die "No Teensy found. Check the USB cable."
if fuser -s "$PORT"; then
  die "Teensy port is in use. Close other programs using it."
fi

# Build everything before touching the board.
echo "== Building Pi code"
pixi run --frozen build

if [ "$UPLOAD" -eq 1 ]; then
  [ -f /etc/udev/rules.d/00-teensy.rules ] || die "Teensy udev rules are not installed."

  echo "== Compiling firmware"
  arduino-cli compile --fqbn "$FQBN" --build-path "$BUILD_DIR" "$SKETCH"

  USB_PORT="$(arduino-cli board list | awk '$2 == "teensy" && !found { print $1; found = 1 }')"
  [ -n "$USB_PORT" ] || die "arduino-cli does not see the Teensy."

  pause "Turn 12 V OFF (the magnet turns on at boot)."

  # Teensy Loader opens a window on the Pi desktop.
  export DISPLAY="${DISPLAY:-:0}"
  arduino-cli upload --fqbn "$FQBN" -p "$USB_PORT" --input-dir "$BUILD_DIR" "$SKETCH"

  pause "Wait for Teensy Loader to finish (press the Teensy button if asked)."
  sleep 2
  PORT="$(find_port)" || die "Teensy did not come back after upload."
fi

pause "Clear moving parts and turn 12 V on if needed."

# The launch command is shared with tools/dashboard/run_pi.sh --brain.
exec scripts/run_show.sh "$PORT" "${LAUNCH_ARGS[@]}"
