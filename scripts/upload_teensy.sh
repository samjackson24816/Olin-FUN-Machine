#!/usr/bin/env bash
# Compile and upload the final firmware (firmware/teensy) to a Teensy 4.1,
# then open the serial monitor.
# Turn the 12 V supply off before running this. The electromagnet turns on when
# the firmware boots and stays on until MAGNET 0 or STOP.

# Written with guidence from claude, will clean up later
set -euo pipefail

FQBN="teensy:avr:teensy41"
SKETCH="$(cd "$(dirname "$0")/../firmware/teensy" && pwd)"

# The upload port (usb:...) changes with the USB socket, so look it up each time.
UPLOAD_PORT="$(arduino-cli board list | awk '$2 == "teensy" && !found { print $1; found = 1 }')"
if [ -z "$UPLOAD_PORT" ]; then
  echo "No Teensy found. Check the USB cable (it must carry data), or press the" >&2
  echo "button on the Teensy, then run this again." >&2
  exit 1
fi

echo "Uploading $SKETCH to $UPLOAD_PORT"
arduino-cli compile --fqbn "$FQBN" "$SKETCH"
# If the Teensy doesn't restart into program mode by itself, the upload fails, but
# Teensy Loader still has the new firmware and flashes it when the button is
# pressed. So carry on to the prompt below instead of quitting.
if ! arduino-cli upload --fqbn "$FQBN" -p "$UPLOAD_PORT" "$SKETCH"; then
  echo
  echo "Automatic upload failed. Press the button on the Teensy now to flash it."
fi

echo
echo "Check that Teensy Loader has finished (press the Teensy's button if it is waiting)."
read -r -p "Then press Enter to open the serial monitor... "

# macOS names the port /dev/cu.usbmodem*, Linux names it /dev/ttyACM*.
shopt -s nullglob
PORTS=(/dev/cu.usbmodem* /dev/ttyACM*)
shopt -u nullglob
if [ "${#PORTS[@]}" -eq 0 ]; then
  echo "No serial port found (/dev/cu.usbmodem* or /dev/ttyACM*). Did the upload finish?" >&2
  exit 1
fi
if [ "${#PORTS[@]}" -gt 1 ]; then
  echo "More than one USB serial port: ${PORTS[*]}" >&2
  echo "Unplug the other devices, then run this again." >&2
  exit 1
fi

echo "Serial monitor on ${PORTS[0]}. Type a command (try PING) and press Enter."
echo "Ctrl+C quits."
exec arduino-cli monitor -p "${PORTS[0]}" --config baudrate=115200
