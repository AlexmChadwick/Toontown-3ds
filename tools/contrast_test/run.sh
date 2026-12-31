#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$DIR/../.."
OUT="$DIR/out"
mkdir -p "$OUT"

CXXFLAGS=(-std=c++17 -Wall -Wextra -Werror -fno-exceptions -fno-rtti
          -I"$DIR/stubs" -I"$DIR" -I"$ROOT/source")

"${CXX:-g++}" "${CXXFLAGS[@]}" \
    "$DIR/contrast_test.cpp" \
    "$DIR/draw_host.cpp" \
    "$DIR/stubs_ui.cpp" \
    "$ROOT/source/ui/theme.cpp" \
    "$ROOT/source/ui/page_text.cpp" \
    "$ROOT/source/ui/battle_panel.cpp" \
    "$ROOT/source/ui/book_pages/page_disguise.cpp" \
    "$ROOT/source/ui/shop_panel.cpp" \
    "$ROOT/source/ui/minigame_purchase_panel.cpp" \
    "$ROOT/source/ui/shop_rules.cpp" \
    "$ROOT/source/ui/gag_data.cpp" \
    "$ROOT/source/ui/focus.cpp" \
    "$ROOT/source/ui/pad_tables.cpp" \
    "$ROOT/tools/nettest/log_host.cpp" \
    -o "$OUT/contrast_test"

"$OUT/contrast_test"
