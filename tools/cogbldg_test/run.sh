#!/bin/bash
# Run from the repository root. TT_DATA enables the baked street and floor checks.
set -euo pipefail
python3 -I -B tools/cogbldg_test/run_test.py
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
link=-Wl,--gc-sections
if [[ $(uname -s) == Darwin ]]; then link=-Wl,-dead_strip; fi
clang++ -std=c++17 -O1 -ffunction-sections -fdata-sections "$link" \
    -fsanitize=address,undefined -fno-omit-frame-pointer -fno-rtti -fno-exceptions \
    -Itools/anim_test/stubs -Isource -Itools/perf_test/stubs \
    tools/cogbldg_test/ride.cpp source/net/{client,client_cogdo,datagram}.cpp \
    source/world/collision.cpp -o "$out/ride"
(cd "$out" && unset TT_DATA && ./ride)
if [[ -n ${TT_DATA:-} ]]; then
    mkdir -p "$out/sdmc:/3ds/toontown3ds"
    ln -s "$(cd "$TT_DATA" && pwd)" "$out/sdmc:/3ds/toontown3ds/data"
    (cd "$out" && ./ride)
fi
