#!/bin/sh
# Native tests of the core (timing, files, scene chains, player, pad-only acceptance flows, layout pictures).
# Usage: tests/run-tests.sh [output dir]   (pictures go to <dir>/pictures as SVG and PNG)
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-${TMPDIR:-/tmp}/ostim-director-tests}
mkdir -p "$here/../build-tests"
nice -n 10 g++ -std=c++23 -O1 -g -Wall -Wno-unused -Wno-missing-field-initializers \
  -I"$here/../src/core" -I"${SKSE_TOOLCHAIN:-$HOME/Programs/skse-toolchain}/deps" \
  "$here/tests.cpp" "$here"/../src/core/*.cpp -o "$here/../build-tests/tests"
"$here/../build-tests/tests" "$out"
if command -v rsvg-convert >/dev/null; then
  for f in "$out"/pictures/*.svg; do rsvg-convert -w 1280 "$f" -o "${f%.svg}.png"; done
fi
