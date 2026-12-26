#!/usr/bin/env bash
# Repo hygiene gate: no em/en dashes in tracked text files, pinned .dc checksums.
# Host only; no emulator, server or native build is started here.
set -euo pipefail
cd "$(dirname "$0")/../.."

if [ -x .venv/bin/python ]; then
    python_bin=.venv/bin/python
elif command -v python3 >/dev/null 2>&1; then
    python_bin=python3
else
    echo "hygiene_test: UNAVAILABLE (no python3)"
    exit 0
fi

"$python_bin" -I tools/hygiene_test/check_hygiene.py
