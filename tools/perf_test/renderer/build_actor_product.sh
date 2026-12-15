#!/bin/bash
# Standalone QA executable only. Does not build or modify the game installation.
set -euo pipefail
cd "$(dirname "$0")/../../.."
: "${DEVKITPRO:?Set DEVKITPRO to the devkitPro installation}"
out=sdmc-out/actor-product
mkdir -p "$out"
"${DEVKITARM:-$DEVKITPRO/devkitARM}/bin/arm-none-eabi-g++" \
    -Wall -Wextra -Werror -O2 -mword-relocations -ffunction-sections \
    -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft \
    -I"$DEVKITPRO/libctru/include" -D__3DS__ -std=gnu++17 -fno-rtti -fno-exceptions \
    -Isource -specs=3dsx.specs tools/perf_test/renderer/actor_product.cpp \
    source/render/actor_matrix.cpp -L"$DEVKITPRO/libctru/lib" -lcitro3d -lctru -lm \
    -o "$out/actor_product.elf"
"$DEVKITPRO/tools/bin/3dsxtool" "$out/actor_product.elf" "$out/actor_product.3dsx"
printf 'Built %s/actor_product.3dsx\n' "$out"
