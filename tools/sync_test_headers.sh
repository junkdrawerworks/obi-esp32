#!/usr/bin/env bash
# Copy the shared headers from firmware/cellmate into the test sketches that use them
# (the Arduino IDE only compiles files inside a sketch's own folder).
set -euo pipefail
cd "$(dirname "$0")/.."
cp firmware/cellmate/config.h firmware/hw_tests/T2_pullups/
for h in config.h lxt_decode.h makita_bus.h battery.h; do cp firmware/cellmate/$h firmware/hw_tests/T3_battery_link/; done
echo "headers synced"
