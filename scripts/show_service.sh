#!/usr/bin/env bash
# The show, as a service (scripts/service/fun-show.service). Each run: pull, build, then run
# the show on the real hardware. The brain always starts in the quiet "reboot" scene; the spare
# button starts the show from there. When the show stops for any reason (holding the spare
# button 5 s, a crash, a reboot) systemd runs this again, so it pulls, builds and starts over.
#
# Until the show is up, the Pi's screen says what is happening (scripts/status_screen.sh):
# starting up, downloading, building, waiting for the Teensy.
#
# Teensy firmware is NOT uploaded here (that needs 12 V off): use pixi run upload-teensy.
# Logs: pixi run show-logs   (journalctl --user-unit fun-show -f)

# Wrapped in main so bash reads the whole file before running it: the pull may rewrite it.
main() {
  set -uo pipefail
  cd "$(dirname "$0")/.." || exit 1
  export PATH="$HOME/.local/bin:$HOME/.pixi/bin:$PATH"
  export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"

  # mpv needs the desktop (Wayland) for the videos. At boot it comes up after this service.
  local waited=0
  until [ -S "$XDG_RUNTIME_DIR/wayland-0" ]; do
    [ $((waited % 15)) = 0 ] && log "waiting for the desktop (Wayland) to start"
    sleep 1
    waited=$((waited + 1))
  done
  # Just booted: give the desktop and the sound system a moment to settle.
  local up
  up="$(cut -d. -f1 /proc/uptime)"
  if [ "$up" -lt 90 ]; then
    log "just booted, waiting $((90 - up)) s for the desktop and sound to settle"
    status "STARTING UP\\nPlease wait"
    sleep $((90 - up))
  fi

  status "RESTARTING\\nChecking for new code"
  if ! FUN_STATUS_SCREEN=1 scripts/pull_and_build.sh --show; then
    log "build failed: running the last build instead"
    status "BUILD FAILED\\nRunning the last good build"
    sleep 5
  fi
  sync_units
  if [ ! -f install/setup.bash ]; then
    log "nothing is built, trying again"
    status "NOTHING BUILT\\nTrying again"
    sleep 10
    exit 1
  fi

  local port=""
  waited=0
  while true; do
    for p in /dev/serial/by-id/usb-Teensyduino_*; do
      [ -e "$p" ] && port="$p" && break
    done
    if [ -n "$port" ] && ! fuser -s "$port" 2>/dev/null; then
      break
    fi
    if [ $((waited % 30)) = 0 ]; then
      if [ -z "$port" ]; then
        log "no Teensy found, waiting (check the USB cable)"
        status "NO TEENSY\\nCheck the USB cable"
      else
        log "the Teensy port is in use by another program, waiting:"
        fuser -v "$port" 2>&1 || true
        status "TEENSY BUSY\\nAnother program has its port"
      fi
    fi
    port=""
    sleep 1
    waited=$((waited + 1))
  done

  log "starting the show $(git rev-parse --short HEAD) on $port (hold spare 5 s to restart)"
  # The message stays until the show's own screen is up, then goes.
  status "STARTING THE SHOW\\n$(git log -1 --format='%h  %s' | cut -c1-48)"
  scripts/status_screen.sh stop 15
  exec scripts/run_show.sh "$port"
}

log() { echo "[$(date "+%F %T")] $*"; }
status() { scripts/status_screen.sh show "$1"; }

# Keep the installed systemd units (written by scripts/service/install.sh) in step with the repo,
# so a pulled change to them needs no reinstall. A changed fun-show.service counts from the
# show's next start (restarting it here would stop this very script). A changed
# fun-autobuild.service is restarted now, without waiting for it: the auto-builder is idle or
# just starting a build (this show's build is done), and loses nothing but that build's start.
sync_units() {
  local unit dir="$HOME/.config/systemd/user" changed=""
  for unit in fun-show fun-autobuild; do
    [ -f "$dir/$unit.service" ] || continue  # not installed as a service: leave it alone
    if ! sed "s|REPO|$PWD|g" "scripts/service/$unit.service" | cmp -s - "$dir/$unit.service"; then
      sed "s|REPO|$PWD|g" "scripts/service/$unit.service" > "$dir/$unit.service" &&
        log "updated the installed $unit.service from the repo" && changed="$changed $unit"
    fi
  done
  [ -n "$changed" ] || return 0
  systemctl --user daemon-reload || { log "systemctl daemon-reload failed"; return 0; }
  if [[ "$changed" == *fun-autobuild* ]]; then
    systemctl --user --no-block restart fun-autobuild || log "restarting fun-autobuild failed"
  fi
}

main "$@"
