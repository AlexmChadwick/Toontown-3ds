#!/bin/bash
# From the repository root, with TT_DATA pointing at a full installed SD bake.
set -euo pipefail
git rev-parse HEAD
data=${TT_DATA:-sdmc-out/3ds/toontown3ds/data}
export TMPDIR=${TMPDIR:-"$PWD"}
out=$(mktemp -d "$TMPDIR/oldperf.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
ulimit -c 0

run() {
    local test=$1
    shift
    echo "Checking $test"
    "${CXX:-c++}" -std=c++17 -fno-rtti -fno-exceptions -Isource "$@" -o "$out/$test"
    if [[ $test == config ]]; then
        "$out/$test" "$out/server.txt"
    elif [[ $test == ttc_links ]]; then
        "$out/$test" "$data"
    elif [[ $test == zone_open ]]; then
        # glibc rchar; before exact metadata reads 2200 read 553312, 2300 598241 bytes.
        "$out/$test" 500000 "$data"/zones/{2000,2200,2300}.tz
    else
        "$out/$test"
    fi
}

run data_paths -O2 tools/perf_test/data_paths.cpp source/core/data_paths.cpp
run map_key -O2 source/ui/test/map_key_test.cpp
run map_controls -O2 source/ui/test/map_controls_test.cpp
run butterflies -O2 -iquote tools/perf_test/wings tools/perf_test/butterflies.cpp source/world/butterflies.cpp
run ui_strips -O2 -Itools/perf_test/stubs tools/perf_test/ui_strips.cpp
run config tools/perf_test/config.cpp source/core/config.cpp
run legacy_hq tools/perf_test/legacy_hq.cpp
run nametags tools/perf_test/nametags.cpp
run hood tools/perf_test/hood.cpp source/quest/quest_{data,text}.cpp
run ttc_links tools/perf_test/ttc_links.cpp source/world/collision.cpp
for test in owner remote_net street_interest extensions; do
    run "$test" "tools/perf_test/$test.cpp" source/net/*.cpp source/game/*_logic.cpp \
        source/game/name_tables.cpp source/quest/quest_{data,text}.cpp \
        source/world/{toon_dna,suit_path,level_spec}.cpp tools/nettest/log_host.cpp -lpthread
done
run projection source/ui/test/projection_test.cpp
run zone_open tools/perf_test/zone_open.cpp source/world/{zone,collision}.cpp
echo 'All host checks exited 0'
