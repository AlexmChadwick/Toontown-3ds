#!/usr/bin/env bash
# Run after make. Inspect the ARM objects that actually ship, including the
# frame owners that do not draw a Debug tab during their battles.
set -euo pipefail
objects=${1:-build}
dump="${DEVKITARM:?Set DEVKITARM to the devkitARM directory}/bin/arm-none-eabi-objdump"
for owner in main ui boss_battle ceo_battle cj_battle cogdo_runtime; do
    "$dump" -drC "$objects/$owner.o" | awk -v owner="$owner" '
        /^[[:xdigit:]]+ </ { debug = index($0, "<tt::ui::Ui::drawDebug(") }
        /R_ARM_(CALL|JUMP24)/ && ($NF == "mallinfo" || $NF == "vramSpaceFree") {
            if (owner == "ui" && !debug) bad = 1
            calls[$NF]++
        }
        END {
            # Main keeps the boot and one-second autotest samples.
            expected = owner == "main" ? 2 : owner == "ui" ? 1 : 0
            printf "%s: %d heap, %d VRAM sites, expected %d each\n", owner, calls["mallinfo"], calls["vramSpaceFree"], expected
            exit bad || calls["mallinfo"] != expected || calls["vramSpaceFree"] != expected
        }
    '
done
