#!/bin/bash
# Keep the QA checklist to finding rows and verification results.
set -euo pipefail
doc=docs/qa-fixes-3ds-perf.md
awk '
    NR == 1 && /^# / { next }
    /^## Verification$/ { results = 1; next }
    /^\| .* \|$/ { rows[results + 0]++; next }
    NF { print FILENAME ":" FNR ": unexpected text"; bad = 1 }
    END { exit bad || rows[0] < 3 || rows[1] < 3 }
' "$doc"

# Keep the two exceptions to frame pacing visible in each reference.
for file in AGENTS.md source/world/zone.h "$doc"; do
    for rule in 'New at 30 fps gets 8 ms per update' 'Blocking loads get a separate 8 ms per pass'; do
        grep -Fq "$rule" "$file" || { echo "$file needs '$rule'" >&2; exit 1; }
    done
done
