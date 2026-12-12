#!/usr/bin/env bash
# Exercise macOS shared SD behavior without launching an emulator.
set -euo pipefail
. tools/dev/azahar_macos.sh
LOCK=$(mktemp -d)
trap 'rm -rf "$LOCK"' EXIT
SD="$LOCK/shared SD"
CFG="$LOCK/profile.ini"
printf '%s\n' '[Audio]' 'volume=0' 'volume\default=false' > "$CFG"
verify_azahar_mute
for duplicate in 'volume=1' ' volume=1' 'volume = 1' 'volume\default = true'; do
    printf '%s\n' '[Audio]' 'volume=0' 'volume\default=false' '  [Audio] ' "$duplicate" > "$CFG"
    if verify_azahar_mute 2>/dev/null; then exit 1; fi
done
for settings in 'volume=0.6' 'volume=0' 'volume=0\nvolume\\default=true'; do
    printf '[Audio]\n%b\n' "$settings" > "$CFG"
    if verify_azahar_mute 2>/dev/null; then exit 1; fi
done
mkdir "$SD"
unset TT_PORT TT_TOKEN TT_HOST TT_OFFLINE
printf 'prior' > "$SD/log.txt"
printf 'profile' > "$SD/load_profile.txt"
printf 'old' > "$SD/shot_a.bin"
prepare_test_sd
grep -qx online=0 "$SD/server.txt"
printf 'new' > "$SD/shot_a.bin"
printf 'new' > "$SD/shot_b.bin"
printf 'temp' > "$SD/log.txt"
restore_test_sd
[[ $(cat "$SD/log.txt") == prior && $(cat "$SD/shot_a.bin") == old ]]
[[ $(cat "$SD/load_profile.txt") == profile && ! -e "$SD/shot_b.bin" && ! -e "$SD/server.txt" ]]
TT_PORT=12345 prepare_test_sd
grep -qx host=127.0.0.1 "$SD/server.txt"
grep -qx online=1 "$SD/server.txt"
restore_test_sd
touch "$SD/server.txt"
if prepare_test_sd 2>/dev/null; then exit 1; fi
restore_test_sd
[[ -e "$SD/server.txt" ]]
rm "$SD/server.txt"
prepare_test_sd
cp() { return 1; }
if restore_test_sd; then exit 1; fi
[[ -f "$AZ_SAVE/log.txt" ]]
unset -f cp
restore_test_sd

# Mock Launch Services to check startup ordering without touching the real app.
printf '%s\n' '[Audio]' 'volume=0' 'volume\default=false' > "$CFG"
swiftc() {
    [[ "$2" == -o && "$3" == "$LOCK/hide_azahar" ]] || return 1
    printf '%s\n' '#!/bin/bash' '[[ "$1" == 4242 ]]' > "$3"
    chmod +x "$3"
}
open() {
    [[ -x "$LOCK/hide_azahar" ]] || return 1
    [[ "$#" == 6 && "$1 $2 $3 $4 $5" == "-g -j -n /Applications/Azahar.app --args" && "$6" == "$LOCK/Test title.app" ]] || return 1
    touch "$LOCK/opened"
}
pgrep() { [[ -f "$LOCK/opened" ]] && echo 4242; }
azahar_owned() { [[ "$AZ_PID" == 4242 ]]; }
caffeinate() { :; }
LOCK=$(cd "$LOCK" && pwd)
start_azahar "$LOCK/Test title.app"
[[ -f "$LOCK/opened" ]]
rm "$LOCK/opened"
swiftc() { return 1; }
if start_azahar "$LOCK/Test title.app"; then exit 1; fi
[[ ! -e "$LOCK/opened" ]]

swiftc() { printf '%s\n' '[Audio]' 'volume=1' 'volume\default=false' > "$CFG"; }
if start_azahar "$LOCK/Test title.app" 2>/dev/null; then exit 1; fi
[[ ! -e "$LOCK/opened" ]]
printf '%s\n' '[Audio]' 'volume=0' 'volume\default=false' > "$CFG"
swiftc() { :; }
pgrep() { echo 1234; }
if start_azahar "$LOCK/Test title.app"; then exit 1; fi
[[ ! -e "$LOCK/opened" ]]
