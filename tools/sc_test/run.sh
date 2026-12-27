#!/usr/bin/env bash
# Upstream ToonTask vectors and the real Client and ChatMenu queues.
set -euo pipefail
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$DIR/../.."
CXX="${CXX:-clang++}"
OUT=$(mktemp -d "${TMPDIR:-/tmp}/tt_sc_test.XXXXXXXX")
trap 'rm -rf -- "$OUT"' EXIT
flags=(-std=gnu++17 -O1 -g -Wall -Wextra -Werror -fno-rtti -fno-exceptions -I"$ROOT/source"
       '-fsanitize=address,undefined' -fno-sanitize-recover=all -fno-omit-frame-pointer)
quests=("$ROOT/source/quest/quest_data.cpp" "$ROOT/source/quest/quest_text.cpp")
"$CXX" "${flags[@]}" "$DIR/sc_test.cpp" "${quests[@]}" -o "$OUT/sc_test"
"$OUT/sc_test" "$DIR/vectors.txt"
"$CXX" "${flags[@]}" "$ROOT"/source/net/*.cpp "$ROOT"/source/game/*_logic.cpp \
    "$ROOT/source/game/name_tables.cpp" "${quests[@]}" "$ROOT/source/world/toon_dna.cpp" \
    "$ROOT/source/world/suit_path.cpp" "$ROOT/source/world/level_spec.cpp" \
    "$ROOT/tools/nettest/log_host.cpp" "$DIR/client.cpp" -lpthread -o "$OUT/client"
"$OUT/client"
"$CXX" "${flags[@]}" -I"$DIR/stubs" -I"$ROOT/tools/perf_test/stubs" \
    "$DIR/menu.cpp" "$ROOT/source/ui/chat_menu.cpp" "$ROOT/source/ui/speedchat_data.cpp" \
    "${quests[@]}" -o "$OUT/menu"
"$OUT/menu"
