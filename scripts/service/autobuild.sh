#!/usr/bin/env bash
# Runs as fun-autobuild.service: every INTERVAL seconds, pull the checked-out branch and build
# each new commit, so the next restart of the show (hold spare 5 s) has little left to build.
# It does not restart the show. Logs: journalctl --user-unit fun-autobuild -f

# Wrapped in main so bash reads the whole file before running it: the pull may rewrite it.
main() {
  local interval="${INTERVAL:-30}"
  local repo
  repo="$(cd "$(dirname "$0")/../.." && pwd)"
  echo "[$(date "+%F %T")] watching $repo every ${interval}s"
  while true; do
    "$repo/scripts/pull_and_build.sh" --watch
    sleep "$interval"
  done
}

main "$@"
