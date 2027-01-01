#!/bin/bash
# Commands run from the perf checkout; no emulator or live AI is launched.
set -euo pipefail
bash tools/perf_test/check_docs.sh
OUT=sdmc-out/perf
mkdir -p "$OUT"
python3 -I -B tools/perf_test/frame_report_test.py
.venv/bin/python -I -B tools/perf_test/crowd_travel_test.py
FLAGS=(-std=c++17 -O2 -g -Wall -Wextra -Werror -Isource)
SANITIZERS=("-fsanitize=address,undefined" -fno-omit-frame-pointer)
clang++ "${FLAGS[@]}" "${SANITIZERS[@]}" -Itools/anim_test/stubs tools/perf_test/ttc_mask.cpp -o "$OUT/ttc_mask"
python3 -I -B tools/perf_test/ttc_doors.py --runtime "$OUT/ttc_mask" romfs/baked/ttc_sz.ttm
clang++ "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/profile.cpp source/core/profile.cpp tools/nettest/log_host.cpp -o "$OUT/profile"
"$OUT/profile" | tee "$OUT/profile.log"
rg -q "test hitch.*hitch total 125" "$OUT/profile.log"
rg -q 'prof: late 2 vblanks busy 18.00 ms wait 15.00 largest dplace 10.00 next place 5.00' "$OUT/profile.log"
test "$(grep -c 'prof: late ' "$OUT/profile.log")" = 3
rg -q "sync hitch.*hitch total 78.00 busy 48.00 ms largest place 38.00 wait 30.00 sync 28.00 x1 at 00123456" "$OUT/profile.log"
rg -q "second wait.*hitch total 65.00 busy 30.00 ms largest loads 30.00 wait 35.00" "$OUT/profile.log"
rg -q 'compact.*peak ui 3.00' "$OUT/profile.log"
test "$(grep -c 'prof: .compact.' "$OUT/profile.log")" = 1
test "$(grep -c 'prof: .verbose.' "$OUT/profile.log")" = 14
test "$(grep -c 'prof: \[play\]' "$OUT/profile.log")" = 2
test "$(grep -c ' pace ' "$OUT/profile.log")" = 1
rg -q 'prof: \[play\] frames 25 .* pace 3001 ms target 60 submitted 115 starts 114 late 5 longest 4 vblanks$' "$OUT/profile.log"
clang++ "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/sfx_stage.cpp -o "$OUT/sfx_stage"
"$OUT/sfx_stage" romfs/baked/audio/*.tsnd
clang++ "${FLAGS[@]}" "${SANITIZERS[@]}" -Itools/anim_test/stubs tools/perf_test/batch_bounds.cpp -o "$OUT/batch_bounds"
"$OUT/batch_bounds"
clang++ "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/placed_bounds.cpp -o "$OUT/placed_bounds"
"$OUT/placed_bounds"
clang++ "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/flat_facing.cpp -o "$OUT/flat_facing"
"$OUT/flat_facing"
bash tools/perf_test/renderer/run.sh
for NAME in prefill sfx_prefix hot_paths text nearest quality; do
    clang++ "${FLAGS[@]}" tools/perf_test/$NAME.cpp -o "$OUT/$NAME"
    "$OUT/$NAME"
done
clang++ "${FLAGS[@]}" tools/perf_test/hood.cpp source/quest/quest_{data,text}.cpp -o "$OUT/hood"
"$OUT/hood"
clang++ -Itools/perf_test/stubs "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/text_cache.cpp -o "$OUT/text_cache"
"$OUT/text_cache"
clang++ -Itools/perf_test/stubs "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/asset_batch.cpp tools/nettest/log_host.cpp -o "$OUT/asset_batch"
"$OUT/asset_batch"
clang++ -Itools/perf_test/loader_stubs "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/asset_open.cpp -o "$OUT/asset_open"
"$OUT/asset_open" romfs/baked/audio/*.tsnd
clang++ -Itools/perf_test/loader_stubs "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/interior_preview.cpp -o "$OUT/interior_preview"
"$OUT/interior_preview"
clang++ -Itools/perf_test/fence_stubs -Itools/perf_test/loader_stubs -D__3DS__ "${FLAGS[@]}" "${SANITIZERS[@]}" \
    tools/perf_test/zone_fence.cpp source/world/collision.cpp -o "$OUT/zone_fence"
"$OUT/zone_fence"
# Boot streams without frames, so the shared upload allowance starts with the loop.
# Comments are stripped first: a disabled call must not satisfy the guard.
startupGuard() {
    python3 -I -B tools/perf_test/strip_comments.py "$1" | awk '
        /^[[:space:]]*place\.zone\(\)\.paceUploads\(\);/ { paced = 1 }
        /^[[:space:]]*while \(aptMainLoop\(\)\)/ { ready = paced; exit }
        END { exit !ready }
    '
}
startupGuard source/main.cpp
# Negative tests: a line-commented or block-commented call must fail the guard.
python3 -I -B - source/main.cpp "$OUT" <<'EOF'
import sys
text = open(sys.argv[1]).read()
call = 'place.zone().paceUploads();'
assert text.count(call) == 1
lines = text.split('\n')
at = next(i for i, line in enumerate(lines) if call in line)
mutant = lines[:]
mutant[at] = '// ' + mutant[at]
open(sys.argv[2] + '/main_line_comment.cpp', 'w').write('\n'.join(mutant))
mutant = lines[:at] + ['/*'] + lines[at:at + 1] + ['*/'] + lines[at + 1:]
open(sys.argv[2] + '/main_block_comment.cpp', 'w').write('\n'.join(mutant))
EOF
for mutant in main_line_comment main_block_comment; do
    if startupGuard "$OUT/$mutant.cpp"; then
        echo "startup guard accepted a commented-out paceUploads call: $mutant" >&2
        exit 1
    fi
done
.venv/bin/python -I -B tools/factory_test/run_test.py > "$OUT/factory.log" 2>&1
clang++ "${FLAGS[@]}" tools/perf_test/facility.cpp source/world/level_spec.cpp -o "$OUT/facility"
"$OUT/facility"
clang++ "${FLAGS[@]}" source/ui/test/projection_test.cpp -o "$OUT/projection"
"$OUT/projection"
clang++ -Itools/perf_test/stubs "${FLAGS[@]}" "${SANITIZERS[@]}" tools/perf_test/autotest.cpp source/core/autotest.cpp tools/nettest/log_host.cpp -o "$OUT/autotest"
"$OUT/autotest"
