#!/bin/sh
# Build Juno and run it in the iOS Simulator (no Bluetooth there), with any launch arguments given. Demo data, unless
# they include -liveHub: then its buttons work the real fan and heater.
set -e
cd "$(dirname "$0")"
SIM=$(xcrun simctl list devices available | awk -F '[()]' '/iPhone 18 Pro \(/ {print $2; exit}')
xcodegen generate -q
xcodebuild -project Juno.xcodeproj -scheme Juno -configuration Debug -destination "id=$SIM" \
  -derivedDataPath build -quiet build
xcrun simctl boot "$SIM" 2>/dev/null || true
open -b com.apple.iphonesimulator 2>/dev/null || true
xcrun simctl install "$SIM" build/Build/Products/Debug-iphonesimulator/Juno.app
xcrun simctl launch --terminate-running-process "$SIM" com.justinwallace.juno "$@" >/dev/null
case " $* " in
*" -liveHub "*) echo "Juno running in the Simulator on the REAL van (live after about 10 s)." ;;
*) echo "Juno running in the Simulator (demo data)." ;;
esac
