#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
suite=tools/minigame_test
out=$(mktemp -d "${TMPDIR:-/tmp}/minigames.XXXXXX")
trap 'rm -rf "$out"' EXIT
if [[ -n "${OTT:-}" ]]; then
    "${PY:-.venv/bin/python}" -I -B "$suite/record.py" "$OTT" > "$out/messages.inc"
    diff -u "$suite/messages.inc" "$out/messages.inc"
fi
"${CXX:-clang++}" -std=c++17 -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
    -fsanitize=address,undefined -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$suite/stubs" -Isource "$suite/replay.cpp" tools/nettest/log_host.cpp \
    source/net/{client,datagram}.cpp source/game/{pairing,cannon,ring,target,tug,diving,cog_thief,ice,race,maze,pattern,vine}_{game,logic}.cpp -o "$out/replay"
"$out/replay"
