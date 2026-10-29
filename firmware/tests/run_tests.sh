#!/usr/bin/env bash
# Compile and run the decoder tests on the PC (Ubuntu / WSL, needs g++).
set -euo pipefail
cd "$(dirname "$0")"
g++ -std=c++17 -Wall -Wextra -O1 -o /tmp/cellmate_tests test_decode.cpp
/tmp/cellmate_tests
