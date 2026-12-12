#!/usr/bin/env bash
# Unattended Azahar run in Old 3DS mode with the scripted autotest.
#
#   [NEW3DS=1] [CLEAN_SD=1: blank SD like a fresh card, no data/ and no server.txt] [NO_AUTOTEST=1: no trigger files]
#   [TT_OFFLINE=1 | TT_PORT=n TT_TOKEN=name] [TT_DATA=dir] (Linux, isolated per run)
#   [SHOTS_DECODE=bottom|top] decode one screen only (raw dumps are always kept in out-dir/bin)
#   [AUTOTEST_FROM=label] [AUTOTEST_UNTIL=label] [AUTOTEST_ONLY=prefix,prefix] [AUTOTEST_EXTRA="line;line"] tools/dev/azahar_test.sh [app.3dsx|installed .app] [seconds] [out-dir]
#
# Temporarily switches Azahar to Old 3DS / 1x / both screens / no update check,
# then always restores the user's config. Leaves log.txt and decoded shot PNGs in out-dir.
set -euo pipefail
PER_RUN=
cd "$(dirname "$0")/../.."
APP=${1:-$PWD/toontown3ds.3dsx}
SECS=${2:-62}
OUT=${3:-$(mktemp -d)}
if [ "$(uname)" = Darwin ]; then
    . tools/dev/azahar_macos.sh
    if pgrep -x azahar >/dev/null; then
        echo "An existing Azahar session is using this profile." >&2
        exit 1
    fi
    CFG="$HOME/Library/Application Support/Azahar/config/qt-config.ini"
    AZ_DATA="$HOME/Library/Application Support/Azahar"
else
    # Linux: the extracted AppImage (azahar.AppImage --appimage-extract), run under Xvfb.
    # Every run gets its own config, data (sdmc/nand/sysdata) and process group, so parallel agents
    # never share a config, a log or each other's emulator (no global pkill; only this run's group
    # is killed). TT_DATA overrides which baked data set the run sees (default: this tree's).
    AZ=${AZAHAR:-$HOME/azahar/squashfs-root/AppRun}
    PER_RUN=1
    RUN_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/azahar_run.XXXXXX")
    export XDG_DATA_HOME="$RUN_ROOT/data" XDG_CONFIG_HOME="$RUN_ROOT/config"
    CFG="$XDG_CONFIG_HOME/azahar-emu/qt-config.ini"
    AZ_DATA="$XDG_DATA_HOME/azahar-emu"
    mkdir -p "$XDG_CONFIG_HOME/azahar-emu" "$AZ_DATA"
    if [ -f "$HOME/.config/azahar-emu/qt-config.ini" ]; then
        cp "$HOME/.config/azahar-emu/qt-config.ini" "$CFG"
        for d in nand sysdata; do # system archives / keys the user's install already has
            [ -d "$HOME/.local/share/azahar-emu/$d" ] && cp -a "$HOME/.local/share/azahar-emu/$d" "$AZ_DATA/$d"
        done
    else # first run: let Azahar write its default config (into this run's own dirs)
        setsid timeout -s KILL 15 xvfb-run -a "$AZ" </dev/null >/dev/null 2>&1 || true
    fi
fi
SD="$AZ_DATA/sdmc/3ds/toontown3ds"
mkdir -p "$OUT"
if [ "${APP##*.}" = cia ]; then # install the CIA into this run's own NAND/SD, then boot the installed title
    if [ -z "${PER_RUN:-}" ]; then
        echo "Pass the extracted .app on macOS. CIA installation requires isolated Linux SD storage." >&2
        exit 2
    fi
    setsid timeout -s KILL 120 xvfb-run -a "$AZ" -i "$APP" </dev/null >"$OUT/install.log" 2>&1 || true
    APP=$(find "$AZ_DATA" -path '*title/00040000/0f7a3d00/content/*.app' | head -1)
    echo "installed CIA -> $APP"; [ -n "$APP" ] || { echo "CIA install failed"; exit 2; }
fi
# CLEAN_SD=1 NO_AUTOTEST=1: a truly blank card (not even sdmc:/3ds/toontown3ds); the app makes its own dirs.
if [ -z "${CLEAN_SD:-}" ] || [ -z "${NO_AUTOTEST:-}" ]; then mkdir -p "$SD"; else mkdir -p "$AZ_DATA/sdmc"; fi

# macOS: one run at a time (shared user config; a second run would back up the first one's test
# config as "the user's" and its exit would kill the first run's emulator, which looks exactly like
# an app crash). Linux runs are fully isolated (see above) and need no lock.
LOCK="${TMPDIR:-/tmp}/toontown3ds_azahar_test.lock"
if [ -z "${PER_RUN:-}" ]; then
    if ! mkdir "$LOCK" 2>/dev/null; then
        echo "Profile locked. Check for a running test and saved files in $LOCK." >&2
        exit 1
    fi
    echo $$ > "$LOCK/pid"
fi
cp "$CFG" "$OUT/qt-config.ini.backup"
# App Nap throttles Azahar while its window is hidden: emulated time then falls behind real time
# and the server ejects the client for missing heartbeats (345). Disable it for this run only.
BUNDLE=org.azahar-emu.azahar
if [ "$(uname)" = Darwin ]; then
    NAP_BEFORE=$(defaults read "$BUNDLE" NSAppSleepDisabled 2>/dev/null || echo unset)
    defaults write "$BUNDLE" NSAppSleepDisabled -bool YES
fi
EMU_PGID=
restore() {
    if [ -n "${PER_RUN:-}" ]; then
        [ -n "$EMU_PGID" ] && kill -9 -- "-$EMU_PGID" 2>/dev/null || true # this run's group only
        rm -rf "$RUN_ROOT"
        return
    fi
    stop_azahar
    cp "$OUT/qt-config.ini.backup" "$CFG"
    if [ "$(uname)" = Darwin ]; then
        if [ "$NAP_BEFORE" = unset ]; then defaults delete "$BUNDLE" NSAppSleepDisabled 2>/dev/null || true
        else defaults write "$BUNDLE" NSAppSleepDisabled -bool "$NAP_BEFORE"; fi
    fi
    restore_test_sd || { echo "Recover saved files in $LOCK" >&2; return 1; }
    rm -rf "$LOCK"
}
trap restore EXIT
trap 'exit 130' INT TERM HUP
if [ -z "${PER_RUN:-}" ]; then prepare_test_sd; fi

SEDI=(sed -i); [ "$(uname)" = Darwin ] && SEDI=(sed -i '')
# STEREO=1: 3D slider at max, side-by-side output (shots then include *_right eye dumps).
if [ -n "${STEREO:-}" ]; then
    "${SEDI[@]}" -e 's/^factor_3d=.*/factor_3d=100/' -e 's/^factor_3d\\default=.*/factor_3d\\default=false/' \
        -e 's/^render_3d=.*/render_3d=1/' -e 's/^render_3d\\default=.*/render_3d\\default=false/' "$CFG"
fi
"${SEDI[@]}" -e 's/^is_new_3ds=true/is_new_3ds=false/' -e 's/^is_new_3ds\\default=true/is_new_3ds\\default=false/' \
    -e 's/^resolution_factor=[0-9]*/resolution_factor=1/' -e 's/^layout_option=[0-9]*/layout_option=0/' \
    -e 's/^check_for_update_on_start=true/check_for_update_on_start=false/' \
    -e 's/^volume=.*/volume=0/' -e 's/^volume\\default=true/volume\\default=false/' "$CFG" # muted (the user's volume comes back with the config restore)
# NEW3DS=1: New 3DS mode instead (the default is Old 3DS, the baseline).
if [ -n "${NEW3DS:-}" ]; then
    "${SEDI[@]}" -e 's/^is_new_3ds=false/is_new_3ds=true/' -e 's/^is_new_3ds\\default=false/is_new_3ds\\default=true/' "$CFG"
fi
# No sound device (headless Linux): Auto fails to open cubeb, so pick the Null sink outright.
if [ "$(uname)" != Darwin ] && [ ! -e /dev/snd ]; then
    "${SEDI[@]}" -e 's/^output_type=[0-9]*/output_type=1/' -e 's/^output_type\\default=true/output_type\\default=false/' "$CFG"
fi

rm -f "$SD/log.txt" "$SD"/shot_*.bin
if [ -n "${PER_RUN:-}" ] && [ -z "${CLEAN_SD:-}" ]; then # the baked data set, read-only through a symlink
    ln -sfn "${TT_DATA:-$PWD/sdmc-out/3ds/toontown3ds/data}" "$SD/data"
    # TT_OFFLINE=1: no network at all (never touches another agent's server). TT_PORT/TT_TOKEN:
    # a private server on its own port and account.
    {   echo "port=${TT_PORT:-7198}"; echo "token=${TT_TOKEN:-perf-$$}"
        [ -n "${TT_OFFLINE:-}" ] && echo "online=0"; } > "$SD/server.txt"
fi
# CLEAN_SD=1 CLEAN_TOKEN=name: still no data on the card, only a server.txt with a throwaway
# account token (the built-in server, so a scripted Make-a-Toon never touches a real account).
if [ -n "${CLEAN_SD:-}" ] && [ -n "${CLEAN_TOKEN:-}" ]; then echo "token=$CLEAN_TOKEN" > "$SD/server.txt"; fi
# PANIC_TEST=1: the app panics on purpose during boot (keeps the panic screen as panic_top.raw).
if [ -n "${PANIC_TEST:-}" ]; then : > "$SD/panic_test"; fi
if [ -z "${NO_AUTOTEST:-}" ]; then
: > "$SD/autotest"
if [ -n "${AUTOTEST_FROM:-}" ]; then echo "from $AUTOTEST_FROM" >> "$SD/autotest"; fi
if [ -n "${AUTOTEST_UNTIL:-}" ]; then echo "until $AUTOTEST_UNTIL" >> "$SD/autotest"; fi
if [ -n "${AUTOTEST_ONLY:-}" ]; then echo "only $AUTOTEST_ONLY" >> "$SD/autotest"; fi
# AUTOTEST_EXTRA: more trigger lines, separated by ';' (e.g. "tutorial;shots off").
if [ -n "${AUTOTEST_EXTRA:-}" ]; then printf '%s\n' "$AUTOTEST_EXTRA" | tr ';' '\n' >> "$SD/autotest"; fi
# AUTOTEST_FE=1 runs the front-end script (title, Pick-a-Toon, Make-a-Toon, names) instead; it
# reads the same from/until/only lines from its own trigger file.
if [ -n "${AUTOTEST_FE:-}" ]; then cp "$SD/autotest" "$SD/autotest_fe"; else rm -f "$SD/autotest_fe"; fi
fi
if [ "$(uname)" = Darwin ]; then
    start_azahar "$APP"
else
    setsid xvfb-run -a -s "-screen 0 1280x800x24" "$AZ" "$APP" </dev/null >/dev/null 2>&1 &
    EMU_PGID=$!
fi
sleep "$SECS" & wait $! # interruptible: a TERM runs restore() at once
if [ -z "${PER_RUN:-}" ]; then stop_azahar; fi

cp "$SD/log.txt" "$OUT/log.txt" 2>/dev/null || echo "no log.txt written"
cp "$SD"/*.raw "$OUT/" 2>/dev/null || true
if [ -n "${PER_RUN:-}" ]; then
    for f in "$SD"/*.txt; do
        case "$f" in */server.txt|*/log.txt) continue ;; esac
        if [ -f "$f" ]; then cp "$f" "$OUT/"; fi
    done
fi
if ls "$SD"/shot_*.bin >/dev/null 2>&1; then
    # Raw dumps first: decoding a long script's ~200 shots takes minutes, and a run killed
    # mid-decode (a caller's timeout) would otherwise lose every shot with the run dir.
    mkdir -p "$OUT/bin" && cp "$SD"/shot_*.bin "$OUT/bin/"
    SHOTS=("$OUT"/bin/shot_*.bin)
    # SHOTS_DECODE=bottom|top decodes one screen only (the other stays raw in out-dir/bin).
    [ -n "${SHOTS_DECODE:-}" ] && SHOTS=("$OUT"/bin/shot_*_"$SHOTS_DECODE".bin)
    .venv/bin/python -I tools/dev/decode_shot.py "${SHOTS[@]}" --out-dir "$OUT" >/dev/null
fi
tail -c 1000000 "$AZ_DATA/log/azahar_log.txt" > "$OUT/azahar_log.txt" 2>/dev/null || true # emulator-side failures (last 1 MB)
grep -c -E "PANIC|Unreachable" "$AZ_DATA/log/azahar_log.txt" \
    | sed 's/^/emulator panics: /' || true
echo "results in $OUT"
