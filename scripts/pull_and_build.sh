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
#
# While a build runs it fetches every CHECK_INTERVAL seconds (default 20). If the branch has moved
# on (and can be fast-forwarded), the build is cancelled, the newer commit is pulled and that one
# is built instead, all without letting go of the lock. A cancelled build does not count as tried
# or failed. colcon only rebuilds what changed, so the cancelled work is mostly not lost.
#
# The show comes first (a reset should get into the show fast). When --show finds the background
# auto-builder (--watch) building, it fetches: if that build is for an older commit than the
# newest on origin, it asks it to stop (the cancel file), and the auto-builder hands over the lock
# within a second; the show then pulls and builds the newest. If the background build is already
# for the newest commit, the show waits for it, as that is quicker than starting over.
#
# While the show waits for a build or builds, the screen says which commit, which colcon packages
# are building and for how long, every STATUS_INTERVAL seconds (default 15), so it never looks stuck.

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
  # Who is building what, since when ("--watch <commit> <start time>"), while a build runs, for a
# waiting --show to read.
  owner_file="$state_dir/fun-machine-build.owner"
  # A --show waiting for the lock writes the commit of the background build it wants stopped.
  cancel_file="$state_dir/fun-machine-build.cancel"
  build_mode="$mode"

  exec 9> "$state_dir/fun-machine-build.lock"
  if ! flock -n 9; then
    log "another pull/build is running, waiting for it"
    status "UPDATING\\nWaiting for the background build"
    if [ "$mode" = --show ]; then
      wait_for_lock_as_show
    else
      flock 9
    fi
  fi
  # Ours now: whatever the last holder left there is about it, not us.
  rm -f "$owner_file" "$cancel_file"

  # The build runs in its own process group; take all of it down if this script is stopped.
  build_pid=""
  cancelled_for=""
  trap 'stop_build; exit 130' INT
  trap 'stop_build; exit 143' TERM

  local head prev_tried rc stuck=""
  local done_file="$ok_file"
  [ "$mode" = --watch ] && done_file="$tried_file"
  while true; do
    pull
    head="$(git rev-parse HEAD)"
    # Cancelled for a newer commit, but the pull could not get to it (local changes in the
    # way?): build what is here, and do not cancel again for that same commit.
    if [ -n "$cancelled_for" ] && [ "$head" != "$cancelled_for" ]; then
      stuck="$cancelled_for"
    fi
    cancelled_for=""
    if [ -f install/setup.bash ] && [ "$head" = "$(cat "$done_file" 2>/dev/null)" ]; then
      return 0
    fi

    log "building ${head:0:7}"
    status "BUILDING ${head:0:7}\\nThis can take a few minutes"
    prev_tried="$(cat "$tried_file" 2>/dev/null || true)"
    echo "$head" > "$tried_file"
    build "$head" "$stuck"
    rc=$?
    case "$rc" in
      0)
        echo "$head" > "$ok_file"
        log "build OK ${head:0:7}"
        return 0
        ;;
      3|4)
        # Cancelled: put back what was tried before, so this commit does not count as tried.
        if [ -n "$prev_tried" ]; then echo "$prev_tried" > "$tried_file"; else rm -f "$tried_file"; fi
        # 4: stopped for the show, which builds the newest itself. Let go of the lock.
        [ "$rc" = 4 ] && return 0
        ;;
      *)
        log "build FAILED ${head:0:7}"
        return 1
        ;;
    esac
  done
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

# --show only: wait for the lock, but stop a background build of an older commit (see the top).
# Looks again whenever the background build moves on to another commit.
wait_for_lock_as_show() {
  local owner seen="" owner_mode owner_head owner_start newer rc next_fetch=0 next_status=0
  local waiting_on=""
  until flock -w 1 9; do
    owner="$(cat "$owner_file" 2>/dev/null || true)"
    read -r owner_mode owner_head owner_start <<< "$owner"
    if [ -n "$waiting_on" ] && [ "$owner" = "$seen" ] && [ "$SECONDS" -ge "$next_status" ]; then
      status "UPDATING ${owner_head:0:7}\\nBackground build: $(progress "$owner_start")"
      next_status=$((SECONDS + ${STATUS_INTERVAL:-15}))
    fi
    [ -n "$owner" ] && [ "$owner" != "$seen" ] || continue
    [ "$owner_mode" = --watch ] || continue
    [ "$SECONDS" -ge "$next_fetch" ] || continue
    newer="$(newer_commit "$owner_head")"
    rc=$?
    if [ "$rc" = 2 ]; then
      next_fetch=$((SECONDS + 10))  # fetch failed (no network, or the auto-builder was fetching too)
      continue
    fi
    seen="$owner"
    if [ "$rc" = 0 ]; then
      log "background build of ${owner_head:0:7} is older than ${newer:0:7}, stopping it"
      status "NEWER CODE FOUND\\nStopping the background build"
      echo "$owner_head" > "$cancel_file"
      waiting_on=""
    else
      log "background build of ${owner_head:0:7} is the newest, waiting for it"
      status "UPDATING ${owner_head:0:7}\\nFinishing the background build: $(progress "$owner_start")"
      waiting_on="$owner_head"
      next_status=$((SECONDS + ${STATUS_INTERVAL:-15}))
    fi
  done
}

# What is building and for how long, e.g. "fun_core (4:12)", for the build started at $1 (from
# date +%s). The packages come from colcon's event log of the build running now.
progress() {
  local secs pkgs
  secs=$(( $(date +%s) - ${1:-$(date +%s)} ))
  pkgs="$(awk '/\) JobStarted:/ { on[$2] = 1 } /\) JobEnded:/ { delete on[$2] }
    END { for (p in on) { gsub(/[()]/, "", p); list = list (list == "" ? "" : ", ") p }; print list }' \
    log/latest_build/events.log 2>/dev/null)"
  printf '%s (%d:%02d)' "${pkgs:-starting}" $((secs / 60)) $((secs % 60))
}

# The branch commit on origin, if it is newer than $1 and can be fast-forwarded to. Else fails:
# 2 if the fetch failed, 1 if there is nothing newer. Fetches, but leaves the checked-out files
# alone.
newer_commit() {
  local built="$1" branch remote_sha
  branch="$(git branch --show-current)"
  [ -n "$branch" ] || return 1
  timeout 30 git fetch --quiet origin "$branch" 2>/dev/null || return 2  # no network: keep going
  remote_sha="$(git rev-parse "origin/$branch" 2>/dev/null)" || return 1
  [ "$remote_sha" != "$built" ] || return 1
  git merge-base --is-ancestor "$built" "$remote_sha" 2>/dev/null || return 1
  echo "$remote_sha"
}

# Run the build for commit $1, checking for a newer commit every CHECK_INTERVAL seconds (but not
# $2, a commit the pull could not get to). Returns the build's status, 3 if it was cancelled
# because a newer commit is there (then cancelled_for holds that commit), or 4 if a waiting
# --show asked for it to stop (checked every second).
build() {
  local head="$1" stuck="$2" newer waited=0 rc start next_status
  local interval="${CHECK_INTERVAL:-20}"
  # set -m puts the build in its own process group, so a cancel can kill all of it: pixi,
  # colcon, cmake, make and the compilers.
  set -m
  pixi run --frozen build &
  build_pid=$!
  set +m
  start="$(date +%s)"
  next_status=$((SECONDS + ${STATUS_INTERVAL:-15}))
  echo "$build_mode $head $start" > "$owner_file"
  while kill -0 "$build_pid" 2>/dev/null; do
    sleep 1
    if [ "$SECONDS" -ge "$next_status" ]; then
      status "BUILDING ${head:0:7}\\n$(progress "$start")"
      next_status=$((SECONDS + ${STATUS_INTERVAL:-15}))
    fi
    if [ "$(cat "$cancel_file" 2>/dev/null)" = "$head" ]; then
      log "the show is starting, stopping the build of ${head:0:7} and handing over to it"
      stop_build
      rm -f "$cancel_file"
      return 4
    fi
    waited=$((waited + 1))
    [ "$waited" -ge "$interval" ] || continue
    waited=0
    newer="$(newer_commit "$head")" || continue
    [ "$newer" != "$stuck" ] || continue
    kill -0 "$build_pid" 2>/dev/null || break  # finished while fetching: keep that result
    log "newer commit ${newer:0:7}, cancelling build of ${head:0:7}"
    status "NEWER CODE FOUND\\nRestarting the build"
    stop_build
    cancelled_for="$newer"
    return 3
  done
  wait "$build_pid"
  rc=$?
  build_pid=""
  rm -f "$owner_file"
  return "$rc"
}

# Stop the running build, if any: SIGTERM to its whole process group and every process under it
# (make deletes a half-written target when it gets SIGTERM), then SIGKILL whatever is left after
# 10 s.
stop_build() {
  [ -n "${build_pid:-}" ] || return 0
  local pids waited=0
  mapfile -t pids < <(descendants "$build_pid")
  pids+=("$build_pid")
  kill -TERM -- "-$build_pid" "${pids[@]}" 2>/dev/null
  while [ "$waited" -lt 10 ] && alive "${pids[@]}"; do
    sleep 1
    waited=$((waited + 1))
  done
  if alive "${pids[@]}"; then
    log "build did not stop, killing it"
    kill -KILL -- "-$build_pid" "${pids[@]}" 2>/dev/null
  fi
  wait "$build_pid" 2>/dev/null
  build_pid=""
  rm -f "$owner_file"
  return 0
}

# Every process below PID $1 (children, their children, ...), one per line.
descendants() {
  ps -A -o pid= -o ppid= | awk -v root="$1" '
    { parent[$1] = $2 }
    END {
      for (p in parent) {
        q = parent[p]
        while (q != "" && q != root && q in parent && q > 1) q = parent[q]
        if (q == root) print p
      }
    }'
}

# True if any of these PIDs is still running. A killed process its parent has not reaped yet
# (a zombie, state Z) is done, so it does not count.
alive() {
  grep -qv '^Z' < <(ps -o stat= -p "$(IFS=,; echo "$*")" 2>/dev/null)
}

main "$@"
exit $?
