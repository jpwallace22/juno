#!/bin/sh
# Build the watch app and run it on the Apple Watch Ultra 4 simulator with demo data: its buttons work only the demo.
set -e
cd "$(dirname "$0")"
SIM="Apple Watch Ultra 4 (49mm)"
xcodegen generate -q
xcodebuild -project Juno.xcodeproj -scheme JunoWatch -destination "platform=watchOS Simulator,name=$SIM" \
  -derivedDataPath build -quiet build
xcrun simctl boot "$SIM" 2>/dev/null || true
open -b com.apple.iphonesimulator 2>/dev/null || true
xcrun simctl install "$SIM" build/Build/Products/Debug-watchsimulator/JunoWatch.app
xcrun simctl launch "$SIM" com.justinwallace.juno.watchkitapp >/dev/null && echo "Juno launched on the watch simulator (demo data)."
