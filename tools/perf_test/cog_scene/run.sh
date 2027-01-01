#!/bin/bash
# From the repository root. TT_DATA (optional) is a full installed SD bake.
set -euo pipefail
python3 -I -B tools/perf_test/cog_scene/order_test.py
temp=$(mktemp -d)
trap 'rm -rf -- "$temp"' EXIT
for name in world morph world_fast morph_fast; do
    printf 'constexpr u8 %s_shbin[] = {0}; constexpr u32 %s_shbin_size = 1;\n' "$name" "$name" > "$temp/${name}_shbin.h"
done
link=-Wl,--gc-sections
if [[ $(uname -s) == Darwin ]]; then link=-Wl,-dead_strip; fi
here=tools/perf_test/cog_scene
mkdir "$temp/work"
flags=(-std=c++17 -Wall -Wextra -Werror -O1 -ffp-contract=off -ffunction-sections -fdata-sections
    "-fsanitize=address,undefined" -fno-omit-frame-pointer)
"${CXX:-clang++}" "${flags[@]}" "$link" -I"$temp" -I"$here" -Itools/anim_test/stubs -Isource -Itools/perf_test/stubs \
    -include "$here/prefix.h" "$here/scene.cpp" source/render/{renderer,actor_matrix,model}.cpp \
    source/world/{cog_buildings,cog_interior,toon_dna,suit_path,level_spec}.cpp \
    source/net/*.cpp source/game/*_logic.cpp source/game/name_tables.cpp source/quest/quest_{data,text}.cpp \
    -lpthread -o "$temp/scene"
"$temp/scene" "$temp/work" ${TT_DATA:+"$(cd "$TT_DATA" && pwd)"}
