#!/usr/bin/env bash
# A full-screen status message on the Pi's screen, for when the show is not running: while the
# fun-show service boots, pulls, builds and waits for the Teensy (scripts/show_service.sh and
# scripts/pull_and_build.sh). Big white text on black, in one mpv window that stays open while
# the message changes.
#
# Usage: scripts/status_screen.sh show "TEXT"   open the window if needed and show TEXT (\n = new line)
#        scripts/status_screen.sh stop [SECONDS] close the window now, or SECONDS from now
#
# It never fails: with no mpv or no desktop it does nothing, so it can never stop the show.

main() {
  export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
  if [ -z "${WAYLAND_DISPLAY:-}" ] && [ -S "$XDG_RUNTIME_DIR/wayland-0" ]; then
    export WAYLAND_DISPLAY=wayland-0
  fi
  SOCK="$XDG_RUNTIME_DIR/fun-status-screen.sock"
  PID_FILE="$XDG_RUNTIME_DIR/fun-status-screen.pid"

  case "${1:-}" in
    show) show "${2:-}" ;;
    stop) stop "${2:-0}" ;;
    *) echo "Usage: $0 show TEXT | stop [SECONDS]" >&2 ;;
  esac
  return 0
}

running_pid() {
  local pid
  pid="$(cat "$PID_FILE" 2>/dev/null)" || return 1
  [ -n "$pid" ] && kill -0 "$pid" 2>/dev/null && echo "$pid"
}

# Send one mpv IPC command, given as a JSON array.
ipc() {
  python3 - "$SOCK" "$1" <<'EOF' 2>/dev/null
import json, socket, sys
s = socket.socket(socket.AF_UNIX)
s.settimeout(1)
s.connect(sys.argv[1])
s.sendall((json.dumps({"command": json.loads(sys.argv[2])}) + "\n").encode())
s.recv(4096)
EOF
}

show() {
  local text="${1//\\n/$'\n'}"
  local json_text
  json_text="$(python3 -c 'import json,sys; print(json.dumps(sys.argv[1]))' "$text" 2>/dev/null)" || return
  command -v mpv > /dev/null || return
  [ -n "${WAYLAND_DISPLAY:-}" ] || return

  if ! running_pid > /dev/null; then
    rm -f "$SOCK"
    # A black picture that never ends, with the message as on-screen text in the middle.
    setsid mpv --no-config --really-quiet --no-audio --input-terminal=no \
      --no-input-default-bindings --input-vo-keyboard=no --cursor-autohide=always \
      --fs --force-window=yes --keep-open=yes \
      --osd-level=1 --osd-font-size=64 --osd-align-x=center --osd-align-y=center \
      --osd-border-size=0 --osd-msg1="$text" --input-ipc-server="$SOCK" \
      "av://lavfi:color=c=black:s=1280x720:r=2" > /dev/null 2>&1 < /dev/null &
    echo $! > "$PID_FILE"
    return
  fi
  # mpv opens its IPC socket a moment after it starts, longer on a busy Pi (a build running):
  # a message sent before then was lost, and the screen kept the old one. So try for up to 5 s.
  local tries=0
  until ipc "[\"set_property\", \"osd-msg1\", $json_text]"; do
    tries=$((tries + 1))
    [ "$tries" -lt 10 ] || return
    sleep 0.5
  done
}

stop() {
  local delay="$1" pid
  pid="$(running_pid)" || return
  if [ "$delay" -gt 0 ] 2>/dev/null; then
    # Close this window later, unless another one has replaced it by then.
    ( sleep "$delay"; [ "$(cat "$PID_FILE" 2>/dev/null)" = "$pid" ] && kill "$pid" ) \
      > /dev/null 2>&1 < /dev/null &
    return
  fi
  kill "$pid" 2>/dev/null
  rm -f "$PID_FILE" "$SOCK"
}

main "$@"
