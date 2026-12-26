#!/usr/bin/env bash
# Host tests for bottom-screen bounds, touch areas and text room (Laff, gag counts, Map chips).
# SAN="" builds without sanitizers, for sandboxes where AddressSanitizer cannot read /proc.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT="$(mktemp -d "${TMPDIR:-/tmp}/hud_test.XXXXXX")"
trap 'rm -rf -- "$OUT"' EXIT

read -ra sanitizer <<< "${SAN--fsanitize=address,undefined}"
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -fno-rtti -fno-exceptions \
    "${sanitizer[@]}" -fno-omit-frame-pointer -I"$ROOT/source" \
    "$ROOT/tools/hud_test/hud_test.cpp" \
    "$ROOT"/source/ui/{focus,pad_tables,gag_data}.cpp \
    "$ROOT"/source/quest/quest_{data,text}.cpp \
    "$ROOT/tools/nettest/log_host.cpp" \
    -o "$OUT/hud_test"

cd "$ROOT"
# The focus model logs; show only failures and the summary.
status=0
"$OUT/hud_test" > "$OUT/log" || status=$?
grep -E "^FAIL|^small title|hud_test:" "$OUT/log" | tail -40 || true
exit $status
