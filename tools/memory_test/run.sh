#!/usr/bin/env bash
# Invoke with flock /workspace/.native-build.lock bash tools/memory_test/run.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
out=sdmc-out/memory-test
mkdir -p "$out"
flags=(-std=c++17 -O1 -g -Wall -Wextra -Werror -fno-exceptions -fno-rtti
       '-fsanitize=address,undefined' -fno-sanitize-recover=all -Isource)
clang++ "${flags[@]}" -Itools/memory_test tools/memory_test/boot.cpp -o "$out/boot"
"$out/boot"
clang++ "${flags[@]}" -Itools/anim_test/stubs tools/memory_test/model.cpp -o "$out/model"
"$out/model"
