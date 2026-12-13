#!/usr/bin/env bash
# Pull the branch that is checked out (fast-forward only), then build if needed. Used by the
# two Pi services (scripts/service/): the show (show_service.sh) and the background
# auto-builder (autobuild.sh). A lock file keeps them from pulling or building at the same time.
#
# Usage: scripts/pull_and_build.sh --show | --watch
#   --show   build unless this commit already built OK (a failed build is tried again)
#   --watch  build each new commit once, even if that build fails (no retry loop every 30 s)
# Exit status: 0 = built or already up to date, 1 = the build failed.
#
# With FUN_STATUS_SCREEN=1 (set by show_service.sh) it also says what it is doing on the Pi's
# screen (scripts/status_screen.sh). The background auto-builder leaves the screen alone.
#
# Local changes or local commits are never thrown away: the pull is skipped and the code that is
# there is built.

# Wrapped in main so bash reads the whole file before running it: the pull may rewrite it.
main() {
  set -uo pipefail
  local mode="${1:-}"
  case "$mode" in
    --show|--watch) ;;
    *) echo "Usage: $0 --show | --watch" >&2; return 2 ;;
  esac

  cd "$(dirname "$0")/.." || return 1
  export PATH="$HOME/.local/bin:$HOME/.pixi/bin:$PATH"
  local state_dir="${XDG_STATE_HOME:-$HOME/.local/state}"
  local ok_file="$state_dir/fun-machine.built-ok"     # last commit that built OK
  local tried_file="$state_dir/fun-machine.built-tried"  # last commit a build was tried for
  mkdir -p "$state_dir"

  exec 9> "$state_dir/fun-machine-build.lock"
  if ! flock -n 9; then
    log "another pull/build is running, waiting for it"
    status "UPDATING\\nWaiting for the background build"
    flock 9
  fi

  pull

  local head
  head="$(git rev-parse HEAD)"
  local done_file="$ok_file"
  [ "$mode" = --watch ] && done_file="$tried_file"
  if [ -f install/setup.bash ] && [ "$head" = "$(cat "$done_file" 2>/dev/null)" ]; then
    return 0
  fi

  log "building ${head:0:7}"
  status "BUILDING ${head:0:7}\\nThis can take a few minutes"
  echo "$head" > "$tried_file"
  if pixi run --frozen build; then
    echo "$head" > "$ok_file"
    log "build OK ${head:0:7}"
    return 0
  fi
  log "build FAILED ${head:0:7}"
  return 1
}

log() { echo "[$(date "+%F %T")] $*"; }
status() {
  [ "${FUN_STATUS_SCREEN:-0}" = 1 ] && scripts/status_screen.sh show "$1"
  return 0
}

pull() {
  local branch local_sha remote_sha
  branch="$(git branch --show-current)"
  if [ -z "$branch" ]; then
    log "detached HEAD, not pulling"
    return
  fi
  if ! timeout 30 git fetch --quiet origin "$branch"; then
    log "fetch failed (no network?), using the code that is here"
    return
  fi
  local_sha="$(git rev-parse HEAD)"
  remote_sha="$(git rev-parse "origin/$branch" 2>/dev/null || true)"
  if [ -z "$remote_sha" ] || [ "$local_sha" = "$remote_sha" ]; then
    return
  fi
  if ! git merge-base --is-ancestor HEAD "origin/$branch"; then
    log "$branch: local commits not on origin, not pulling"
    return
  fi
  log "$branch: pulling ${local_sha:0:7} -> ${remote_sha:0:7}"
  status "DOWNLOADING NEW CODE\\n${local_sha:0:7} -> ${remote_sha:0:7}"
  git merge --ff-only --quiet "origin/$branch" ||
    log "fast-forward failed (local changes in the way?), using the code that is here"
}

main "$@"
exit $?
