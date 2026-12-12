#!/usr/bin/env bash
# Run ON THE PI: pixi run install-services
# Installs the two user services and turns them on at boot:
#   fun-show       pull, build and run the show; holding the spare button 5 s restarts it
#   fun-autobuild  pull and build new commits in the background (does not restart the show)
# The show starts now too. Stop it with pixi run show-stop before running the show by hand.
set -euo pipefail

REPO="$(cd "$(dirname "$0")/../.." && pwd)"
UNIT_DIR="$HOME/.config/systemd/user"
mkdir -p "$UNIT_DIR"

for unit in fun-show fun-autobuild; do
  sed "s|REPO|$REPO|g" "$REPO/scripts/service/$unit.service" > "$UNIT_DIR/$unit.service"
  echo "Installed $UNIT_DIR/$unit.service"
done

# User services run at boot, without anyone logging in, only with lingering on.
if [ "$(loginctl show-user "$USER" -p Linger --value 2>/dev/null)" != yes ]; then
  echo "Turning on lingering so the services start at boot (asks for the sudo password)"
  sudo loginctl enable-linger "$USER"
fi

systemctl --user daemon-reload
systemctl --user enable fun-show fun-autobuild
systemctl --user restart fun-autobuild
systemctl --user restart fun-show
echo
echo "Running. Logs: pixi run show-logs   Stop: pixi run show-stop   Start: pixi run show-start"
