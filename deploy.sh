#!/bin/bash
# Build Juno once and install it on the connected iPhone and, if it's reachable, the Apple Watch.
# Signed by the paid developer team: profiles last a year. The last line says until when.
#
#   ./deploy.sh        progress per step and build target
#   ./deploy.sh -v     also every compiled file, warning and signing identity
#
# Full xcodebuild output: build/deploy.log
set -eE
cd "$(dirname "$0")"

VERBOSE=0
if [ "${1:-}" = "-v" ] || [ "${1:-}" = "--verbose" ]; then VERBOSE=1; fi

APP=build/Build/Products/Release-iphoneos/Juno.app
BUILD_LOG=build/deploy.log
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

# ---- Logging: "HH:MM:SS LEVEL message" on stderr, coloured on a terminal (NO_COLOR turns it off).

if [ -t 2 ] && [ -z "${NO_COLOR:-}" ]; then
  C_DIM=$'\e[2m' C_INFO=$'\e[36m' C_WARN=$'\e[33m' C_ERROR=$'\e[31m' C_BOLD=$'\e[1m' C_OFF=$'\e[0m'
fi

log() {   # log LEVEL message…
  local level=$1 color=""
  shift
  if [ "$level" = DEBUG ] && [ $VERBOSE = 0 ]; then return 0; fi
  case $level in
    DEBUG) color=$C_DIM ;; INFO) color=$C_INFO ;; WARN) color=$C_WARN ;; ERROR) color=$C_ERROR ;;
  esac
  printf '%s%s%s %s%-5s%s %s\n' "$C_DIM" "$(date +%H:%M:%S)" "$C_OFF" "$color" "$level" "$C_OFF" "$*" >&2
}

die() { log ERROR "$@"; exit 1; }

trap 'log ERROR "Stopped unexpectedly at deploy.sh line $LINENO: $BASH_COMMAND"' ERR

since() { echo "$((SECONDS - $1))s"; }

when() { date -r "$1" "+%a %b %-d, %-I:%M %p"; }   # epoch seconds → "Tue Dec 15, 11:39 AM"

# Runs a slow command, logging "label… 15s" every 15 s so a quiet wait doesn't look like a hang.
# Its output goes to $TMP/out; returns the command's status.
with_progress() {   # with_progress "label" command…
  local label=$1 start=$SECONDS next=15 pid
  shift
  "$@" > "$TMP/out" 2>&1 &
  pid=$!
  while kill -0 $pid 2>/dev/null; do
    sleep 1
    if [ $((SECONDS - start)) -ge $next ]; then
      log INFO "${label}… $(since $start)"
      next=$((next + 15))
    fi
  done
  wait $pid
}

# The useful line out of a devicectl failure.
reason() {
  local r
  r=$(sed -n 's/^ERROR: *//p; s/^ *NSLocalizedFailureReason = //p' "$TMP/out" | head -1)
  echo "${r:-$(grep -v '^ *$' "$TMP/out" | tail -1)}"
}

# ---- Devices

# Paired physical devices as "type|udid|name|os|transport" lines.
list_devices() {
  xcrun devicectl list devices --json-output "$TMP/devices.json" >/dev/null 2>&1 || return 0
  python3 -I -c '
import json, sys
for d in json.load(open(sys.argv[1]))["result"]["devices"]:
    h, p, c = d["hardwareProperties"], d["deviceProperties"], d["connectionProperties"]
    if h.get("reality") != "physical" or c.get("pairingState") != "paired":
        continue
    print("|".join([h.get("deviceType", ""), h.get("udid", ""), p.get("name", "").replace(" ", " "),
                    p.get("osVersionNumber", "?"), c.get("transportType", "?")]))
' "$TMP/devices.json"
}

pick() {   # pick TYPE: sets ID, NAME, OS, VIA for the first paired device of that type
  local line
  line=$(list_devices | grep "^$1|" | head -1) || true
  IFS='|' read -r _ ID NAME OS VIA <<< "$line"
  case $VIA in localNetwork) VIA="Wi-Fi" ;; wired) VIA="USB" ;; esac
}

# ---- Build

RE_TARGET="\(in target '([^']+)'"
RE_COMPILE="^(SwiftCompile|CompileSwift|CompileC) .* (/[^ ]+\.(swift|m|mm|c|cpp))"
RE_SIGN="^CodeSign ([^ ]+)"
RE_IDENTITY="^ +(Signing Identity|Provisioning Profile): +(.*)"

build() {
  local start=$SECONDS files=0 warnings=0 targets="" seen="" compiled="" line status=1 what
  log INFO "Building Juno for ${PHONE_NAME}…"
  while IFS= read -r line; do
    case $line in __EXIT\ *) status=${line#__EXIT }; continue ;; esac
    if [[ $line =~ $RE_TARGET ]]; then
      case " $targets " in *" ${BASH_REMATCH[1]} "*) ;; *)
        targets="$targets ${BASH_REMATCH[1]}"
        log INFO "  target ${BASH_REMATCH[1]}" ;;
      esac
    fi
    if [[ $line =~ $RE_COMPILE ]]; then
      # Once per file, though it compiles once per architecture.
      case "$compiled" in *" ${BASH_REMATCH[2]} "*) ;; *)
        compiled="$compiled ${BASH_REMATCH[2]} "
        files=$((files + 1))
        log DEBUG "    compile ${BASH_REMATCH[2]##*/}" ;;
      esac
    elif [[ $line =~ $RE_SIGN ]]; then
      case ${BASH_REMATCH[1]} in
        *.app|*.appex) log INFO "  signing ${BASH_REMATCH[1]##*/}" ;;
        *) log DEBUG "    signing ${BASH_REMATCH[1]##*/}" ;;
      esac
    elif [[ $line =~ $RE_IDENTITY ]]; then
      log DEBUG "    ${BASH_REMATCH[1]}: ${BASH_REMATCH[2]}"
    elif [[ $line == *"error:"* ]]; then
      # xcodebuild repeats each error in its summary; show each once.
      case $seen in *"$line"*) ;; *)
        seen="$seen
$line"
        log ERROR "  ${line#"$PWD/"}" ;;
      esac
    elif [[ $line == *"warning:"* ]]; then
      warnings=$((warnings + 1))
      log DEBUG "    ${line#"$PWD/"}"
    fi
  done < <(trap - ERR
           xcodebuild -project Juno.xcodeproj -scheme Juno -configuration Release -destination "id=$PHONE" \
             -derivedDataPath build -allowProvisioningUpdates build 2>&1 | tee "$BUILD_LOG"
           echo "__EXIT ${PIPESTATUS[0]}")

  [ "$status" = 0 ] || die "Build failed after $(since $start) (full log: $BUILD_LOG)"
  what="$files files compiled"
  if [ $files = 0 ]; then what="nothing changed"; fi
  if [ $warnings = 1 ]; then warnings="1 warning"; else warnings="$warnings warnings"; fi
  if [ $VERBOSE = 0 ] && [ "$warnings" != "0 warnings" ]; then warnings="$warnings (-v lists them)"; fi
  log INFO "Built in $(since $start): $what, $warnings"
}

# ---- Signing (paid team: a year per profile)

profile_field() {   # $1 = embedded.mobileprovision, $2 = key
  security cms -D -i "$1" 2>/dev/null | plutil -extract "$2" raw - 2>/dev/null
}

expiry() { date -j -u -f "%Y-%m-%dT%H:%M:%SZ" "$(profile_field "$1" ExpirationDate)" +%s; }

# ---- Install

install_on() {   # install_on LABEL DEVICE_ID APP_PATH BUNDLE_ID
  local label=$1 id=$2 app=$3 bundle=$4 start=$SECONDS attempt
  for attempt in 1 2; do   # the watch link drops now and then; one retry usually gets through
    if with_progress "  still installing on the $label" xcrun devicectl device install app --device "$id" "$app"; then
      log INFO "  installed on the $label in $(since $start)"
      break
    fi
    if [ $attempt = 2 ]; then log ERROR "  install on the $label failed: $(reason)"; return 1; fi
    log WARN "  install on the $label failed ($(reason)); retrying"
  done
  if with_progress "  still opening Juno on the $label" xcrun devicectl device process launch --device "$id" "$bundle"; then
    log INFO "  opened Juno on the $label"
  elif grep -qi "locked" "$TMP/out"; then
    log WARN "  the $label is locked, so Juno wasn't opened (it is installed)"
  else
    log WARN "  couldn't open Juno on the $label: $(reason)"
  fi
}

# ---- Run

TOTAL=$SECONDS
DIRTY=""
if ! git diff --quiet HEAD -- 2>/dev/null; then DIRTY=" + uncommitted changes"; fi
log INFO "Source: $(git rev-parse --short HEAD)$DIRTY"

# The builds make a missing Secrets.swift from the example, so they work in CI. Installed, that app can't open.
if [ ! -f Juno/Secrets.swift ] || grep -qF -e '"…"' -e '<subdomain>' Juno/Secrets.swift; then
  die "Not installed: Juno/Secrets.swift is missing or still has the example's values. Copy the real one from the main checkout."
fi

log INFO "Looking for devices…"
pick iPhone
[ -n "$ID" ] || die "No paired iPhone found. Connect it by USB or join the same Wi-Fi, and unlock it."
PHONE=$ID PHONE_NAME=$NAME
log INFO "  iPhone: $NAME (iOS $OS, via $VIA)"
pick appleWatch
WATCH=$ID
if [ -n "$WATCH" ]; then
  log INFO "  watch:  $NAME (watchOS $OS, via $VIA)"
else
  log WARN "  watch:  none paired; installing on the iPhone only"
fi

log INFO "Generating the Xcode project (xcodegen)…"
xcodegen generate -q
mkdir -p build

build   # one build: the iPhone app carries the watch app and its complication inside it
# The earliest expiry of the three is when Juno (phone, watch or complication) stops opening.
UNTIL=$(find "$APP" -name embedded.mobileprovision | while read -r p; do expiry "$p"; done | sort -n | head -1)

log INFO "Installing on the iPhone ($(du -sh "$APP" | cut -f1 | tr -d ' '))…"
install_on iPhone "$PHONE" "$APP" com.justinwallace.juno || die "Couldn't install on the iPhone. Unlock it and run again."

WATCH_OK=1
if [ -n "$WATCH" ]; then
  log INFO "Installing on the watch (over Wi-Fi via the iPhone; often 30–60 s)…"
  install_on watch "$WATCH" "$APP/Watch/JunoWatch.app" com.justinwallace.juno.watchkitapp || WATCH_OK=0
fi

log INFO "${C_BOLD}Done in $(since $TOTAL).${C_OFF} Signed until $(when "$UNTIL"); deploy again before then."
if [ -z "$WATCH" ] || [ $WATCH_OK = 0 ]; then
  log WARN "The watch wasn't updated. Its old copy stops opening when its own signing ends."
  log WARN "Unlock the watch, keep it near the iPhone, and run again."
  exit 1
fi
