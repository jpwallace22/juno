#!/bin/sh
# clang-tidy (.clang-tidy) on the C++ that builds on the Mac, 20 s for all of it. A file that passed is skipped until it,
# any header or the setup changes; --all checks every one. `task lint` runs this.
set -eu
cd "$(dirname "$0")/../.."
passed=.tools/tidy
mkdir -p "$passed"

# The compiler, and on a Mac where its headers are: elsewhere clang-tidy finds them itself.
compiler=$(command -v c++) sdk=
if command -v xcrun >/dev/null; then
  compiler=$(xcode-select -p)/../version.plist
  sdk="-isysroot $(xcrun --show-sdk-path)"
fi
export sdk

# What every file's result depends on.
shared=$(
  {
    find firmware/lib fan-board/lib -name '*.h' | sort
    printf '%s\n' .clang-tidy firmware/platformio.ini scripts/lint/requirements.txt scripts/lint/tidy.sh \
      "$compiler"
  } | xargs shasum -a 256 | shasum -a 256
)
find firmware/lib fan-board/lib -name '*.cpp' | sort | while read -r file; do
  key=$({ echo "$shared"; shasum -a 256 "$file"; } | shasum -a 256 | cut -c1-32)
  if [ "${1:-}" = --all ] || [ ! -e "$passed/$key" ]; then echo "$file $passed/$key"; fi
done | xargs -P 4 -n 2 sh -c '
  .tools/bin/clang-tidy --quiet "$0" -- -std=c++17 $sdk \
    -isystem firmware/.pio/libdeps/native/ArduinoJson/src \
    $(for d in firmware/lib/*/src fan-board/lib/*/src; do echo "-I$d"; done) && touch "$1"'
