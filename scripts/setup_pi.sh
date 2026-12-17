#!/usr/bin/env bash
# One-time setup on the Raspberry Pi. Run it with: pixi run setup-pi   (asks for the sudo password)
# Safe to run again.
#
# button_led_node (button LEDs) and matrix_node (LED matrix) drive their hardware through
# /dev/mem, which needs root. This installs a sudoers rule so the launch file can start those
# two programs as root without a password. The rule allows only them, not everything.
set -euo pipefail

[ "$(id -u)" -eq 0 ] || { echo "Run with sudo: pixi run setup-pi" >&2; exit 1; }

USER_NAME="${SUDO_USER:-pi}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NODE="$ROOT/install/fun_hardware/lib/fun_hardware/button_led_node"
MATRIX="$ROOT/install/fun_hardware/lib/fun_hardware/matrix_node"
RULE="/etc/sudoers.d/fun-machine"

for f in "$NODE" "$MATRIX"; do
  [ -e "$f" ] || { echo "Build first: pixi run build ($f is missing)" >&2; exit 1; }
done

# mpv plays the voice lines, videos and sounds (clip_player_node).
command -v mpv >/dev/null || apt-get install -y mpv

# Real-time scheduling for PipeWire. Without it PipeWire's audio threads are ordinary threads,
# and anything busy on the CPU (a build, video) makes the sound choppy. Debian's PipeWire grants
# real-time priority to the pipewire group (/etc/security/limits.d/25-pw-rlimits.conf); rtkit,
# the other way, is not installed. Takes effect after a reboot.
if getent group pipewire >/dev/null && ! id -nG "$USER_NAME" | tr ' ' '\n' | grep -qx pipewire; then
  usermod -aG pipewire "$USER_NAME"
  echo "Added $USER_NAME to the pipewire group (real-time audio). Reboot for it to take effect."
fi

TMP="$(mktemp)"
# SETENV lets the launch file pass its ROS environment to the node.
echo "$USER_NAME ALL=(root) NOPASSWD:SETENV: $NODE, $MATRIX" > "$TMP"
visudo -cf "$TMP" >/dev/null || { echo "Generated rule is invalid; nothing installed." >&2; rm -f "$TMP"; exit 1; }
install -m 0440 -o root -g root "$TMP" "$RULE"
rm -f "$TMP"
echo "Installed $RULE:"
cat "$RULE"
