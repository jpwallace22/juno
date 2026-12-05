#!/bin/sh
# Build Juno once and install it on the connected iPhone and, if it's reachable, the Apple Watch.
# Re-run weekly: free signing expires after 7 days.
set -e
cd "$(dirname "$0")"

device_id() {   # first physical device whose line matches $1
  xcrun devicectl list devices 2>/dev/null | awk -v kind="$1" '$0 ~ kind && /physical/ && !/unavailable/ {
    for (i = 1; i <= NF; i++) if ($i ~ /^[0-9A-F]{8}-[0-9A-F]{16}$/) { print $i; exit } }'
}

PHONE=$(device_id iPhone)
WATCH=$(device_id Watch)
[ -n "$PHONE" ] || { echo "No connected iPhone found"; exit 1; }

xcodegen generate -q
# One build: the iPhone app carries the watch app inside it.
mkdir -p build
if ! xcodebuild -project Juno.xcodeproj -scheme Juno -configuration Debug -destination "id=$PHONE" \
     -derivedDataPath build -allowProvisioningUpdates -quiet build > build/deploy.log 2>&1; then
  grep -E "error|warning: .*sign" build/deploy.log || tail -20 build/deploy.log
  echo "Build failed (full log: build/deploy.log)"; exit 1
fi
APP=build/Build/Products/Debug-iphoneos/Juno.app

xcrun devicectl device install app --device "$PHONE" "$APP" >/dev/null
echo "iPhone: Juno installed."
xcrun devicectl device process launch --device "$PHONE" com.justinwallace.juno >/dev/null 2>&1 \
  || echo "        (phone locked, so it wasn't opened)"

if [ -n "$WATCH" ]; then
  # The watch link drops now and then; one retry usually gets through.
  if ! xcrun devicectl device install app --device "$WATCH" "$APP/Watch/JunoWatch.app" >/dev/null 2>&1 &&
     ! xcrun devicectl device install app --device "$WATCH" "$APP/Watch/JunoWatch.app" >/dev/null 2>&1; then
    echo "Watch: install failed (connection dropped). Unlock the watch, keep it near the phone, and run again."
    exit 1
  fi
  echo "Watch: Juno installed."
  xcrun devicectl device process launch --device "$WATCH" com.justinwallace.juno.watchkitapp >/dev/null 2>&1 \
    || echo "       (watch locked, so it wasn't opened)"
else
  echo "Watch: not reachable (unlock it and keep it near the iPhone), skipped."
fi
