#!/bin/bash
# From the repository root. Pass <data>/zones/*.tsb, including Punchline (2300).
set -euo pipefail
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
link=-Wl,--gc-sections
if [[ $(uname -s) == Darwin ]]; then link=-Wl,-dead_strip; fi
flags=(-std=c++17 -Wall -Wextra -Werror -O2 -ffp-contract=off -ffunction-sections)
if [[ ${SANITIZE:-0} == 1 ]]; then flags+=("-fsanitize=address,undefined" -fno-omit-frame-pointer); fi
"${CXX:-clang++}" "${flags[@]}" "$link" -Itools/anim_test/stubs -Isource \
    -Itools/perf_test/stubs tools/perf_test/hidden_replay.cpp \
    source/net/*.cpp source/game/*_logic.cpp source/game/name_tables.cpp source/quest/quest_{data,text}.cpp \
    source/world/{toon_dna,suit_path,level_spec}.cpp -lpthread -o "$out/hidden_replay"
"$out/hidden_replay" "$@"
"${CXX:-clang++}" "${flags[@]}" "$link" -Itools/anim_test/stubs -Isource \
    -Itools/perf_test/stubs -include tools/anim_test/remote_stubs.h tools/perf_test/cog_room.cpp \
    source/world/remote_toons.cpp source/world/toon_dna.cpp -o "$out/cog_room"
"$out/cog_room"
