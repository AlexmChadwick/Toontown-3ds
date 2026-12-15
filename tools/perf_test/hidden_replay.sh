#!/bin/bash
# From the repository root. Pass <data>/zones/*.tsb, including Punchline (2300).
set -euo pipefail
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
link=-Wl,--gc-sections
if [[ $(uname -s) == Darwin ]]; then link=-Wl,-dead_strip; fi
flags=(-std=c++17 -Wall -Wextra -Werror -O2 -ffp-contract=off -ffunction-sections)
if [[ ${SANITIZE:-0} == 1 ]]; then flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
"${CXX:-clang++}" "${flags[@]}" "$link" -Itools/anim_test/stubs -Itools/perf_test/stubs \
    -Isource tools/perf_test/hidden_replay.cpp -o "$out/hidden_replay"
"$out/hidden_replay" "$@"
