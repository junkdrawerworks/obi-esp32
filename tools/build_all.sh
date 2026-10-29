#!/usr/bin/env bash
# Compile Cellmate and every hardware test for the XIAO ESP32-C3 (and the main
# sketch for an ESP32-C3 Super Mini), recording each size line in
# firmware/build_sizes.txt. Needs arduino-cli with esp32:esp32 3.x installed.
set -euo pipefail
cd "$(dirname "$0")/.."
CLI=${ARDUINO_CLI:-arduino-cli}
python3 tools/embed_web.py
tools/sync_test_headers.sh
out=firmware/build_sizes.txt
: > "$out"
build() {  # name fqbn path
  local log; log=$("$CLI" compile --fqbn "$2" "$3" 2>&1) || { echo "$log"; echo "BUILD FAILED: $1"; exit 1; }
  local line; line=$(grep "^Sketch uses" <<<"$log")
  echo "$1 | $2 | $line" | tee -a "$out"
}
build cellmate esp32:esp32:XIAO_ESP32C3 firmware/cellmate
build cellmate-supermini esp32:esp32:nologo_esp32c3_super_mini firmware/cellmate
build T1_board_alive esp32:esp32:XIAO_ESP32C3 firmware/hw_tests/T1_board_alive
build T2_pullups esp32:esp32:XIAO_ESP32C3 firmware/hw_tests/T2_pullups
build T3_battery_link esp32:esp32:XIAO_ESP32C3 firmware/hw_tests/T3_battery_link
echo "core: $("$CLI" core list | awk '/^esp32:esp32/{print $1, $2}')" | tee -a "$out"
echo "ALL BUILDS OK"
