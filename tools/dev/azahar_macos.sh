# Shared by the two Azahar runners on macOS. Caller holds the SD/config lock.
AZ_PID=
start_azahar() {
    local attempts=0
    open -g -j -n /Applications/Azahar.app --args "$1" || return 1
    while [ "$attempts" -lt 100 ]; do
        AZ_PID="$(pgrep -x azahar || true)"
        case "$AZ_PID" in
            '') sleep 0.1 ;;
            *[!0-9]*) AZ_PID=; echo 'Ambiguous Azahar PID' >&2; return 1 ;;
            *) caffeinate -i -w "$AZ_PID" </dev/null >/dev/null 2>&1 & return 0 ;;
        esac
        attempts=$((attempts+1))
    done
    echo 'Azahar did not start' >&2
    return 1
}

stop_azahar() {
    local attempts=0
    [ -n "$AZ_PID" ] || return 0
    if ps -p "$AZ_PID" -o comm= | grep -q '/Azahar.app/Contents/MacOS/azahar$'; then
        kill -TERM "$AZ_PID" 2>/dev/null || true
        while kill -0 "$AZ_PID" 2>/dev/null && [ "$attempts" -lt 50 ]; do
            sleep 0.1
            attempts=$((attempts+1))
        done
        if ps -p "$AZ_PID" -o comm= | grep -q '/Azahar.app/Contents/MacOS/azahar$'; then
            kill -KILL "$AZ_PID" 2>/dev/null || true
        fi
    fi
    AZ_PID=
}
