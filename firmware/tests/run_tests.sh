#!/usr/bin/env bash
# Compile and run the PC tests (Ubuntu / WSL, needs g++): the decoder, and when a reading goes to Packrat.
set -euo pipefail
cd "$(dirname "$0")"
out=$(mktemp); trap 'rm -f "$out"' EXIT
g++ -std=c++17 -Wall -Wextra -O1 -o "$out" test_decode.cpp
"$out"
g++ -std=c++17 -Wall -Wextra -O1 -o "$out" test_send_plan.cpp
"$out"
