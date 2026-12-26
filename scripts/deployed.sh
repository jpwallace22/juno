#!/bin/bash
# What `task deploy` last installed of each part, so it can skip one that hasn't changed since. Per part, a fingerprint of the
# files that go into it, in .task/deployed (this Mac's own). Kept only once the install has finished: Task's own `sources`
# would remember one that was killed half way.
#
#   deployed.sh same PART       succeeds if PART is as it was last installed
#   deployed.sh start PART      before installing: takes the fingerprint
#   deployed.sh done PART       after it: keeps it
set -euo pipefail
cd "$(dirname "$0")/.."

# What goes into the install, by hand: a new input has to be added, or a change to it is skipped.
case ${2:-} in
  server) FILES="server/src server/wrangler.jsonc server/package.json server/bun.lock server/tsconfig.json" ;;
  hub) FILES="firmware/src firmware/lib firmware/include firmware/patches firmware/platformio.ini firmware/partitions_16MB.csv" ;;
  fan) FILES="fan-board/src fan-board/lib fan-board/platformio.ini firmware/lib/fanlink firmware/include/secrets.h
    firmware/patches/nimble-connection-tables.patch" ;; # the other patch is the hub's
  app) FILES="Juno Watch WatchWidgets Shared JunoKit/Sources project.yml" ;;
  *) echo "deployed.sh: same, start or done, then server, hub, fan or app" >&2; exit 2 ;;
esac
KEPT=.task/deployed/$2

fingerprint() {
  # shellcheck disable=SC2086  # a list of paths without spaces
  find $FILES -type f ! -name '*.md' ! -name .DS_Store -print0 | LC_ALL=C sort -z | xargs -0 shasum -a 256 | shasum -a 256
}

case $1 in
  same) [ -f "$KEPT" ] && [ "$(fingerprint)" = "$(cat "$KEPT")" ] ;;
  start) mkdir -p .task/deployed && fingerprint > "$KEPT.installing" ;;
  done) mv "$KEPT.installing" "$KEPT" ;;
  *) echo "deployed.sh: same, start or done" >&2; exit 2 ;;
esac
