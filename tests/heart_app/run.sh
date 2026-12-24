#!/bin/sh
# Builds and runs all the heart app's PC tests in parallel, in about 40 seconds.
# Needs clang++, node, and Chrome or Edge.   Usage: sh tests/heart_app/run.sh [output folder]
cd "$(dirname "$0")/../.." || exit 1
out="${1:-${TMPDIR:-/tmp}}"; t=tests/heart_app
run() { name=$1; shift; ( "$@"; echo "$name exit $?" ) > "$out/app_$name.log" 2>&1; }

sound() { clang++ -std=c++17 -O2 -Wall $t/test_sound.cpp -o "$out/app_sound.exe" && "$out/app_sound.exe"; }
heart() { clang++ -std=c++17 -O2 -Wall $t/test_heart.cpp -o "$out/app_heart.exe" && "$out/app_heart.exe"; }
page()  { node $t/test_page.js; }
app() {   # the sketch itself, with stand-ins for the Arduino and ESP headers
  s="$out/app_headers"; mkdir -p "$s/driver" "$s/esp_adc" "$s/lwip"
  for h in Arduino WiFi driver/gpio esp_adc/adc_continuous esp_heap_caps esp_http_server esp_random esp_timer lwip/sockets; do echo '#include "arduino_stub.h"' > "$s/$h.h"; done
  clang++ -std=c++17 -O2 -Wall -Wno-format-truncation -D_CRT_SECURE_NO_WARNINGS -I "$s" -I $t $t/app_on_pc.cpp -o "$out/app_on_pc.exe" && node $t/test_app.js "$out/app_on_pc.exe"
}
run sound sound & run heart heart & run app app & wait
run page page        # by itself, because some of its tests measure time
cat "$out"/app_sound.log "$out"/app_heart.log "$out"/app_app.log "$out"/app_page.log
! grep -qE "exit [1-9]" "$out"/app_sound.log "$out"/app_heart.log "$out"/app_app.log "$out"/app_page.log
