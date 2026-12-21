#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
testbin=$(mktemp "${TMPDIR:-/tmp}/quest-posters.XXXXXXXX")
trap 'rm -f "$testbin"' EXIT
"${CXX:-clang++}" -std=c++17 -Wall -Wextra -Werror -Isource tools/poster_test/check.cpp \
    source/quest/quest_data.cpp source/quest/quest_text.cpp -o "$testbin"
"$testbin"
