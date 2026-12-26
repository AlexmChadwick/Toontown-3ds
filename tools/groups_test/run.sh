#!/usr/bin/env bash
# Host checks for Groups. No server, no emulator.
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$DIR/../.."

export OTT="${OTT:-$ROOT/ref/open-toontown}"
"${PYTHON:-$ROOT/.venv/bin/python}" -I "$DIR/test_groups.py"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
"${CXX:-c++}" -std=c++17 -Wall -Wextra -I"$ROOT/source" "$DIR/groups_test.cpp" -o "$out/groups_test"
"$out/groups_test"

"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions \
    -I"$ROOT/tools/perf_test/stubs" -I"$ROOT/source" \
    "$DIR/page_test.cpp" "$ROOT/source/ui/book_pages/page_groups.cpp" \
    "$ROOT/source/ui/focus.cpp" "$ROOT/tools/nettest/log_host.cpp" -o "$out/page_test"
"$out/page_test"
