#!/bin/sh
# Builds and runs the PC tests in parallel. Usage: sh tests/run.sh [output folder]
cd "$(dirname "$0")/.." || exit 1
out="${1:-${TMPDIR:-/tmp}}"
for t in dsp heart_rate; do
  ( clang++ -std=c++17 -O2 -Wall "tests/test_$t.cpp" -o "$out/test_$t.exe" && "$out/test_$t.exe"; echo "$t exit $?" ) > "$out/$t.log" 2>&1 &
done
( node tests/test_page.js; echo "page exit $?" ) > "$out/page.log" 2>&1 &
wait
cat "$out/dsp.log" "$out/heart_rate.log" "$out/page.log"
! grep -qE "exit [1-9]" "$out/dsp.log" "$out/heart_rate.log" "$out/page.log"
