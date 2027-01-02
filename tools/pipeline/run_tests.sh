#!/bin/bash
# Pipeline tests that need no game assets. PY=<python with the pinned wheels>.
# TT_DETAIL_ZONES=<baked zones> also compares all 23 release zones with their hashes.
set -uo pipefail
cd "$(dirname "$0")"
py=${PY:-../../.venv/bin/python}
failed=0
for test in portable extract etc1 collide ground_split far_color ttc_detail near_detail; do
    echo "== $test"
    "$py" -I -B "test_$test.py" || failed=1
done
exit $failed
