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
