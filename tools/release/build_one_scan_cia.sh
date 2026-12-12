#!/usr/bin/env bash
# Single installer with the full game data in RomFS. Settings and DSP firmware stay external.
#
#   DATA=/path/to/sdmc-out/3ds/toontown3ds/data tools/release/build_one_scan_cia.sh [out.cia]
#
# Needs DEVKITPRO, makerom and bannertool on PATH, and a built toontown3ds.elf
# (make; the Makefile's own 3dsx keeps the small dev RomFS).
set -euo pipefail
DATA=${DATA:?set DATA to the complete baked game data directory}
DATA=$(cd "$DATA" && pwd)
OUT=${1:-$PWD/toontown3ds-one-scan.cia}
OUT=$(cd "$(dirname "$OUT")" && pwd)/$(basename "$OUT")
[[ "$OUT" == *.cia && ! -d "$OUT" ]] || { echo "expected an output .cia file" >&2; exit 1; }
cd "$(dirname "$0")/../.."
RSF=${RSF:-$PWD/tools/release/one_scan.rsf}
META=${META:-tools/release/meta}
WORK=$(mktemp -d "$(dirname "$OUT")/.cia.XXXXXXXX")
trap 'rm -rf "$WORK"' EXIT
STAGE=${STAGE:-$WORK/romfs}
python3 tools/release/stage_game.py "$DATA" "$STAGE"
STAGE=$(cd "$STAGE" && pwd)

# 3D HOME Menu banner (CBMD + BCWAV). Regenerate with tools/banner/build.sh (needs ref/resources).
if [ "${SKIP_BANNER_BUILD:-1}" != 1 ]; then
  RESOURCES="${RESOURCES:-$PWD/ref/resources}" OUT_DIR="$PWD/$META" "$PWD/tools/banner/build.sh"
fi
export PATH="$PWD/tools/banner/bin:${PATH:-}"

if [ -f "$META/banner.bnr" ]; then
  cp "$META/banner.bnr" "$WORK/banner.bnr"
else
  echo "error: missing $META/banner.bnr (run tools/banner/build.sh)" >&2
  exit 1
fi

bannertool makesmdh -s "Toontown 3DS" -l "Unofficial Open Toontown client" -p "toontown-3ds contributors" \
    -f visible,allow3d,recordusage \
    -i "$META/icon.png" -o "$WORK/icon.icn" >/dev/null
makerom -f cia -o "$WORK/title.cia" -elf toontown3ds.elf -rsf "$RSF" \
    -icon "$WORK/icon.icn" -banner "$WORK/banner.bnr" -exefslogo -target t \
    -DAPP_ROMFS="$STAGE"
python3 tools/perf_test/cia_profile.py "$WORK/title.cia"
python3 tools/release/verify_content.py "$WORK/title.cia" "$STAGE"
mv "$WORK/title.cia" "$OUT"
ls -l "$OUT"
if command -v sha256sum >/dev/null; then sha256sum "$OUT"; else shasum -a 256 "$OUT"; fi
