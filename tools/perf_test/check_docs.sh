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
