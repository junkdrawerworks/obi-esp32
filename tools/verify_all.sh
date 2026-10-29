#!/usr/bin/env bash
# Run every check: compile all sketches, PC tests, regenerate the diagram and guide,
# check the guide against the firmware, and check the guide page in Chromium.
set -euo pipefail
cd "$(dirname "$0")/.."
tools/build_all.sh
bash firmware/tests/run_tests.sh
python3 tools/make_wiring.py
python3 tools/build_guide.py
python3 tools/check_consistency.py
python3 tools/check_guide_page.py
echo "VERIFY ALL OK"
