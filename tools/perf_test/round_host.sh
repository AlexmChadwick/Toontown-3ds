#!/bin/bash
# From the repository root, with TT_DATA pointing at a full installed SD bake.
[ -n "${BASH_VERSION:-}" ] || exec bash "$0" "$@"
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
    elif [[ $test == data_paths ]]; then
        "$out/$test"
        "$out/$test" embedded
    elif [[ $test == place_points ]]; then
        "$out/$test" "$data"/zones/*.pts "$data"/interiors/*.pts
    elif [[ $test == hq_prefetch ]]; then
        "$out/$test" "$(cd "$data/zones" && pwd)"/*.pts
    elif [[ $test == ttc_links ]]; then
        "$out/$test" "$data"
    elif [[ $test == view_sweep ]]; then
        local sweep_status=0
        "$out/$test" "$data/zones" "$out/views.csv" > "$out/views.log" || sweep_status=$?
        cat "$out/views.log"
        python3 -I -B tools/perf_test/view_budget.py "$data/zones" "$out/views.csv" "$out/views.log"
        return "$sweep_status"
    elif [[ $test == zone_preview ]]; then
        "$out/$test" "$data"/zones/{2000,2200,2300}.tz
    elif [[ $test == ride_preview ]]; then
        "$out/$test" "$data/zones"
    elif [[ $test == prefill ]]; then
        "$out/$test" "$data/audio/encntr_general_bg.tsnd" "$data/audio/st_2000.tsnd" "$data/audio/in_2000.tsnd" romfs/baked/audio/ttc_nbrhood.tsnd
    elif [[ $test == zone_open ]]; then
        # glibc rchar; before exact metadata reads 2200 read 553312, 2300 598241 bytes.
        "$out/$test" 500000 "$data"/zones/{2000,2200,2300}.tz
    else
        "$out/$test"
    fi
}

run batch_bounds -O2 -Itools/anim_test/stubs tools/perf_test/batch_bounds.cpp
run flat_facing -O2 tools/perf_test/flat_facing.cpp
TT_DATA="$data" bash tools/perf_test/renderer/run.sh "$data"/zones/{2200,2300}.tz
SANITIZE=1 bash tools/perf_test/hidden_replay.sh "$data"/zones/*.tsb
run place_points -O2 tools/perf_test/place_points.cpp
run data_paths -O2 tools/perf_test/data_paths.cpp source/core/data_paths.cpp
run read_snapshot -O2 tools/perf_test/read_snapshot.cpp
run load_profile -O2 -pthread tools/perf_test/load_profile.cpp
run prop_test -O2 -iquote tools/perf_test/prop_stubs -iquote tools/perf_test/loader_stubs \
    -Itools/perf_test/prop_stubs -Itools/perf_test/loader_stubs tools/perf_test/prop_test.cpp source/world/anim_props.cpp
run player_rate -O2 -Itools/anim_test/stubs -Itools/perf_test/stubs -include tools/perf_test/player_stubs.h tools/perf_test/player_rate.cpp source/world/{player,collision}.cpp tools/collision_test/log_stub.cpp
python3 -I -B tools/perf_test/frame_report_test.py
python3 -I -B tools/perf_test/view_budget_test.py
run zone_card -O2 tools/perf_test/zone_card.cpp
run remote_test -O2 -Itools/anim_test/stubs -Itools/perf_test/stubs -include tools/anim_test/remote_stubs.h \
    tools/anim_test/remote_test.cpp source/world/{remote_toons,toon_dna}.cpp
run gpu_sync -O2 -D__3DS__ -Itools/perf_test/pacing_stubs tools/perf_test/gpu_sync.cpp source/core/gpu_sync.cpp
link=-Wl,--gc-sections
if [[ $(uname -s) == Darwin ]]; then link=-Wl,-dead_strip; fi
clang++ -std=c++17 -O2 -D__3DS__ -Itools/perf_test/fence_stubs -Itools/perf_test/loader_stubs -Isource \
    -fsanitize=address,undefined -fno-omit-frame-pointer tools/perf_test/zone_fence.cpp source/world/collision.cpp -o "$out/zone_fence"
"$out/zone_fence"
run battle_hit -O2 -ffunction-sections -fdata-sections -Itools/perf_test/stubs "$link" tools/perf_test/battle_hit.cpp source/world/battle_camera.cpp
run battle_cache -O2 tools/perf_test/battle_cache.cpp
run room_sounds -O2 tools/perf_test/room_sounds.cpp
run lesson_atlas -O1 -Itools/anim_test/stubs tools/perf_test/lesson_atlas.cpp source/ui/lesson_atlas.cpp source/render/anim.cpp
run mat_preview -O2 -iquote tools/perf_test/mat_stubs -iquote tools/perf_test/loader_stubs -Itools/perf_test/mat_stubs -Itools/perf_test/loader_stubs tools/perf_test/mat_preview.cpp
run prefill -O2 tools/perf_test/prefill.cpp
run ride_preview -O2 -iquote tools/perf_test/loader_stubs -Itools/perf_test/loader_stubs tools/perf_test/ride_preview.cpp
run map_key -O2 source/ui/test/map_key_test.cpp
run map_controls -O2 source/ui/test/map_controls_test.cpp
run butterflies -O2 -iquote tools/perf_test/wings tools/perf_test/butterflies.cpp source/world/butterflies.cpp
run ui_corners -O2 -Itools/perf_test/stubs tools/perf_test/ui_corners.cpp
run ui_strips -O2 -Itools/perf_test/stubs tools/perf_test/ui_strips.cpp
run config tools/perf_test/config.cpp source/core/config.cpp
run legacy_hq tools/perf_test/legacy_hq.cpp
run hq_prefetch -O2 tools/perf_test/hq_prefetch.cpp
run nametags tools/perf_test/nametags.cpp
run laff_labels -O2 source/ui/test/laff_labels_test.cpp
run nametag_edge -O2 source/ui/test/nametag_edge_test.cpp
run hood tools/perf_test/hood.cpp source/quest/quest_{data,text}.cpp
run ttc_links tools/perf_test/ttc_links.cpp source/world/collision.cpp
for test in owner safe_zone remote_net anim_overflow street_interest extensions interop; do
    run "$test" "tools/perf_test/$test.cpp" source/net/*.cpp source/game/*_logic.cpp \
        source/game/name_tables.cpp source/quest/quest_{data,text}.cpp \
        source/world/{toon_dna,suit_path,level_spec}.cpp tools/nettest/log_host.cpp -lpthread
done
run projection source/ui/test/projection_test.cpp
run zone_preview -pthread tools/perf_test/zone_preview.cpp source/world/{zone,collision}.cpp
run view_sweep -O2 tools/perf_test/view_sweep.cpp source/world/{zone,collision}.cpp
run zone_open tools/perf_test/zone_open.cpp source/world/{zone,collision}.cpp
echo 'All host checks exited 0'
