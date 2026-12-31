#!/usr/bin/env bash
set -e

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$DIR/../.."

clang++ -std=c++17 -Wall -Wextra -I"$ROOT/source" \
    "$ROOT/tools/book_test/book_test.cpp" \
    "$ROOT/source/net/client_book.cpp" \
    "$ROOT/source/quest/quest_data.cpp" \
    "$ROOT/source/quest/quest_text.cpp" \
    -o "$DIR/book_test"

"$DIR/book_test"

STUBS="$ROOT/tools/perf_test"
clang++ -std=c++17 -Wall -Wextra -Werror -fno-exceptions -fno-rtti \
    -include "$STUBS/mat_stubs/citro2d.h" -I"$STUBS/stubs" -I"$STUBS/mat_stubs" -I"$ROOT/source" \
    "$DIR/disguise_draw.cpp" "$ROOT/source/ui/book_pages/page_disguise.cpp" \
    "$ROOT/source/ui/focus.cpp" "$ROOT/source/ui/pad_tables.cpp" "$ROOT/tools/nettest/log_host.cpp" \
    -o "$DIR/disguise_draw"
"$DIR/disguise_draw"
