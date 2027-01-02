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

# No free-list reads outside the guard. Audio has its own guard around
# the whole check-and-allocate transaction and must not nest a second one.
for owner in main ui zone memory; do
    "$dump" -drC "$objects/$owner.o" | awk -v owner="$owner" '
        /^[[:xdigit:]]+ </ { snapshot = index($0, "<tt::mem::linearFreeBytes()>") }
        /R_ARM_(CALL|JUMP24)/ {
            if ($NF == "linearSpaceFree" && !snapshot) bad = 1
            if ($NF == "tt::mem::linearFreeBytes()") uses++
            if (snapshot) calls[$NF]++
        }
        END {
            if (owner == "memory") {
                if (!calls["linearSpaceFree"] || !calls["LightLock_Lock"] || !calls["LightLock_Unlock"]) bad = 1
            } else if (!uses) bad = 1
            printf "%s: guarded linear reads %s\n", owner, bad ? "FAIL" : "PASS"
            exit bad
        }
    '
done
