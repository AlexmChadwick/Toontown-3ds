#!/bin/bash
# From the repository root. Optional .tz arguments replay all embedded models.
set -euo pipefail
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
for name in world morph world_fast morph_fast; do
    printf 'constexpr u8 %s_shbin[] = {0}; constexpr u32 %s_shbin_size = 1;\n' "$name" "$name" > "$temp/${name}_shbin.h"
done
here=tools/perf_test/renderer
clang++ -std=c++17 -Wall -Wextra -Werror -O1 -ffp-contract=off -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I"$temp" -I"$here" -Itools/anim_test/stubs -Isource \
    "$here/state.cpp" source/render/renderer.cpp source/render/actor_matrix.cpp -o "$temp/state"
"$temp/state" "$@"
clang++ -std=c++17 -Wall -Wextra -Werror -O2 -ffp-contract=off -fsanitize=address,undefined -fno-omit-frame-pointer \
    -I"$here" -Itools/anim_test/stubs -Isource \
    "$here/actor_product.cpp" source/render/actor_matrix.cpp -o "$temp/actor_product"
"$temp/actor_product"
if [[ -n ${TT_DATA:-} ]]; then
    link=-Wl,--gc-sections
    if [[ $(uname -s) == Darwin ]]; then link=-Wl,-dead_strip; fi
    clang++ -std=c++17 -Wall -Wextra -Werror -O1 -ffp-contract=off -fsanitize=address,undefined \
        -ffunction-sections "$link" -I"$temp" -I"$here" -Itools/anim_test/stubs -Isource \
        -Itools/perf_test/stubs "$here/exteriors.cpp" source/render/renderer.cpp source/render/actor_matrix.cpp \
        -o "$temp/exteriors"
    "$temp/exteriors" "$TT_DATA"
fi
