#!/bin/bash
# Linux host tests. On the shared builder use flock /workspace/.native-build.lock bash tools/fishing_test/run.sh
set -euo pipefail
cd "$(dirname "$0")/../.."
out=$(mktemp -d "${TMPDIR:-$PWD}/fishing.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
flags=(-std=c++17 -O1 -g -Wall -Wextra -Werror -fno-rtti -fno-exceptions
       "-fsanitize=address,undefined" -fno-sanitize-recover=all -fno-omit-frame-pointer)
rules=(source/world/fish_logic.cpp source/world/fish_tables.cpp)
"${CXX:-clang++}" "${flags[@]}" -Isource tools/fishing_test/fishing_test.cpp "${rules[@]}" -o "$out/rules"
"$out/rules"

# Link the real fishing fields and senders without bringing up a socket or the rest of the client.
"${CXX:-clang++}" "${flags[@]}" -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Itools/fishing_test/stubs -Itools/anim_test/stubs -Itools/perf_test/stubs -Isource \
    -include tools/fishing_test/host.h tools/fishing_test/session.cpp "${rules[@]}" \
    source/world/{fishing,player,collision}.cpp source/ui/{fishing_panel,fish_photo}.cpp \
    source/net/{client,datagram}.cpp -o "$out/session"
"$out/session"
