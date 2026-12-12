# Shared by the two Azahar runners on macOS. Caller holds the SD/config lock.
AZ_PID=
AZ_SAVE=
azahar_owned() {
    [ -n "$AZ_PID" ] &&
        [ "$(ps -p "$AZ_PID" -o comm=)" = /Applications/Azahar.app/Contents/MacOS/azahar ] &&
        [[ "$(ps -ww -p "$AZ_PID" -o command=)" == *" $AZ_TITLE" ]]
}

prepare_test_sd() {
    local f tmp
    if [ -n "${CLEAN_SD:-}${CLEAN_TOKEN:-}${PANIC_TEST:-}" ]; then
        echo "Destructive SD tests require an isolated Linux profile" >&2
        return 1
    fi
    for f in server.txt autotest autotest_fe panic_test; do
        if [ -e "$SD/$f" ] || [ -L "$SD/$f" ]; then
            echo "Existing $f in Azahar profile. Leaving it untouched." >&2
            return 1
        fi
    done
    tmp=$(mktemp -d "$LOCK/files.XXXXXX")
    for f in "$SD/log.txt" "$SD/load_profile.txt" "$SD"/shot_*.bin; do
        if [ -L "$f" ]; then echo "Refusing linked SD output" >&2; return 1; fi
        if [ -f "$f" ]; then cp -p "$f" "$tmp/"; fi
    done
    AZ_SAVE="$tmp"
    if [ -n "${TT_PORT:-}" ] && [ -z "${TT_OFFLINE:-}" ]; then
        [[ "${TT_HOST:-127.0.0.1}" == 127.0.0.1 && "$TT_PORT" =~ ^[0-9]{1,5}$ &&
           "${TT_TOKEN:-perf-$$}" =~ ^[A-Za-z0-9._-]+$ ]] || return 1
        printf 'host=127.0.0.1\nport=%s\ntoken=%s\nonline=1\n' "$TT_PORT" "${TT_TOKEN:-perf-$$}" > "$SD/server.txt"
    else
        printf 'host=127.0.0.1\nonline=0\n' > "$SD/server.txt"
    fi
}

restore_test_sd() {
    local f
    [ -n "$AZ_SAVE" ] || return 0
    rm -f "$SD/autotest" "$SD/autotest_fe" "$SD/server.txt" "$SD/log.txt" "$SD/load_profile.txt" "$SD"/shot_*.bin || return 1
    for f in "$AZ_SAVE"/*; do
        if [ -f "$f" ]; then cp -p "$f" "$SD/" || return 1; fi
    done
    AZ_SAVE=
}

verify_azahar_mute() {
    # Never start with an unrecognized profile, a duplicate volume or the default volume.
    awk '
        { sub(/\r$/, "") }
        /^[[:space:]]*\[/ { audio = ($0 ~ /^[[:space:]]*\[[[:space:]]*Audio[[:space:]]*\][[:space:]]*$/) }
        audio && /^[[:space:]]*volume[[:space:]]*=/ { n++; muted = ($0 == "volume=0") }
        audio && /^[[:space:]]*volume\\default[[:space:]]*=/ { d++; custom = ($0 == "volume\\default=false") }
        END { exit !(n == 1 && d == 1 && muted && custom) }
    ' "$CFG" || { echo "Cannot verify muted Azahar audio. Skipping launch." >&2; return 1; }
}

prepare_azahar_helper() {
    # Finish compiling before open so Qt cannot get ahead of the helper.
    swiftc "$(dirname "${BASH_SOURCE[0]}")/hide_azahar.swift" -o "${LOCK:?}/hide_azahar"
}

hide_azahar() {
    # Qt can show its main window again during startup despite open -j.
    # Use the verified PID directly. Do not activate the app or target other windows.
    azahar_owned || return 1
    "$LOCK/hide_azahar" "$AZ_PID"
}

start_azahar() {
    local attempts=0
    verify_azahar_mute || return 1
    prepare_azahar_helper || return 1
    if pgrep -x azahar >/dev/null; then return 1; fi
    verify_azahar_mute || return 1
    AZ_TITLE="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
    open -g -j -n /Applications/Azahar.app --args "$AZ_TITLE" || return 1
    while [ "$attempts" -lt 100 ]; do
        AZ_PID="$(pgrep -x azahar || true)"
        case "$AZ_PID" in
            '') sleep 0.1 ;;
            *[!0-9]*) AZ_PID=; echo 'Ambiguous Azahar PID' >&2; return 1 ;;
            *) if azahar_owned; then
                   caffeinate -i -w "$AZ_PID" </dev/null >/dev/null 2>&1 &
                   hide_azahar
                   return $?
               fi
               AZ_PID=
               sleep 0.1 ;;
        esac
        attempts=$((attempts+1))
    done
    echo 'Azahar did not start' >&2
    return 1
}

stop_azahar() {
    local attempts=0
    [ -n "$AZ_PID" ] || return 0
    if azahar_owned; then
        kill -TERM "$AZ_PID" 2>/dev/null || true
        while kill -0 "$AZ_PID" 2>/dev/null && [ "$attempts" -lt 50 ]; do
            sleep 0.1
            attempts=$((attempts+1))
        done
        if azahar_owned; then
            kill -KILL "$AZ_PID" 2>/dev/null || true
        fi
    fi
    AZ_PID=
}
