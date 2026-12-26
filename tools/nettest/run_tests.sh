#!/bin/bash
# Host-side tests for source/net:
#   1. unit: datagram reader/writer, descriptor tables vs. Panda-packed vectors
#   2. client vs. fake server: full login -> zone flow, remote toon movement
#   3. two clients see each other
#   4. reconnect after the server drops the connection
# Usage: tools/nettest/run_tests.sh            (logs in tools/nettest/out/)
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
PY="$ROOT/.venv/bin/python"
OUT="$HERE/out"
PORT="${PORT:-7298}"
# The main checkout has ref/open-toontown; agent worktrees link the main checkout's ref/ as ref/ref.
TT_ETC="$ROOT/ref/open-toontown/etc"
[ -f "$TT_ETC/otp.dc" ] || TT_ETC="$ROOT/ref/ref/open-toontown/etc"
export TT_ETC
mkdir -p "$OUT"
"$HERE/build.sh" || exit 1
# Do not silently reuse the older tracked fixture when generation fails.
VECTORS="$OUT/dc_vectors.bin"
"$PY" -I -B "$ROOT/tools/dcgen/dcgen.py" "$TT_ETC" --vectors "$VECTORS" || exit 1

fail=0
step() { echo "== $*"; }

step unit
"$OUT/nettest" unit "$VECTORS" > "$OUT/unit.log" 2>&1 || fail=1
tail -3 "$OUT/unit.log"
# A partial last record can still leave hundreds of complete vectors.
"$PY" -I -B -c 'from pathlib import Path; import sys; p=Path(sys.argv[1]); p.with_suffix(".partial").write_bytes(p.read_bytes()[:-1])' "$VECTORS" || exit 1
for invalid in "$OUT/not-a-file/missing" "$OUT/dc_vectors.partial"; do
    if "$OUT/nettest" unit "$invalid" > "$OUT/invalid.log" 2>&1; then
        echo "FAIL: nettest accepted invalid vectors: $invalid"
        fail=1
    fi
done
"$PY" -I -B "$HERE/test_fixture.py" || fail=1
# The short estate test exits before the walking and reconnect checks.
for flag in --expect-zone --dynamic-hop --expect-reconnect; do
    "$OUT/nettest" client --estate "$flag" --seconds 0
    if [ "$?" != 2 ]; then fail=1; fi
done

start_server() {
    "$PY" -I -B "$HERE/fake_server.py" --port "$PORT" "$@" > "$OUT/server.log" 2>&1 &
    SERVER=$!
    for _ in $(seq 50); do grep -q listening "$OUT/server.log" 2>/dev/null && return; sleep 0.1; done
    echo "fake server did not start"; cat "$OUT/server.log"; exit 1
}
stop_server() { kill "$SERVER" 2>/dev/null; wait "$SERVER" 2>/dev/null; }

step "single client"
start_server
"$OUT/nettest" client --fake-server --port "$PORT" --token alice --seconds 25 --expect-zone > "$OUT/client1.log" 2>&1 || fail=1
stop_server
grep -E "ENTERED ZONE|SPAWN|SUIT|summary|client test" "$OUT/client1.log"
grep -q 'test: emote 100000001 id 24 age ' "$OUT/client1.log" || { echo "FAIL: Walker emote missing"; fail=1; }
grep -q "test: SUIT spawn 200000021 \"f\" dept c lvlDist 1 hp 12 sp 200000020 path 11->30 len 5..300 leg 3 state" "$OUT/client1.log" || { echo "FAIL: cog did not generate as expected"; fail=1; }
grep -q "test: SUIT update 200000021 .* state 3" "$OUT/client1.log" || { echo "FAIL: cog setPathState update missing"; fail=1; }
grep -E "gone:" "$OUT/server.log"
grep -q "heartbeats=[2-9]" "$OUT/server.log" || { echo "FAIL: expected >= 2 heartbeats in 25 s"; fail=1; }
grep -q "EJECT" "$OUT/server.log" && { echo "FAIL: client was ejected"; fail=1; }

step "two clients"
start_server
"$OUT/nettest" client --fake-server --port "$PORT" --token bob --seconds 12 --expect-zone > "$OUT/client2a.log" 2>&1 &
A=$!
sleep 3
"$OUT/nettest" client --fake-server --port "$PORT" --token carol --seconds 6 --expect-zone > "$OUT/client2b.log" 2>&1 || fail=1
wait $A || fail=1
stop_server
grep -E "SPAWN|DESPAWN|client test" "$OUT/client2a.log" "$OUT/client2b.log"
grep -q 'SPAWN 1000001[0-9][0-9] "Toon"' "$OUT/client2a.log" || { echo "FAIL: bob did not see carol"; fail=1; }
grep -q 'DESPAWN 1000001' "$OUT/client2a.log" || { echo "FAIL: bob did not see carol leave"; fail=1; }

step "Go Home and manager removal"
start_server --estate
"$OUT/nettest" client --fake-server --port "$PORT" --estate --seconds 15 > "$OUT/estate.log" 2>&1 || fail=1
stop_server
grep -E "ENTERED ZONE|CHECK FAILED|client test" "$OUT/estate.log"

step reconnect
start_server --drop-after 4 --partial-drop prefix
"$OUT/nettest" client --fake-server --port "$PORT" --token dave --seconds 12 --expect-zone --expect-reconnect > "$OUT/client3.log" 2>&1 || fail=1
stop_server
grep -q "partial prefix queued" "$OUT/server.log" || fail=1
grep -E "error in|retry in|ENTERED ZONE|LEFT ZONE|client test" "$OUT/client3.log"

step "reconnect from a dynamic zone"
start_server --drop-after 4 --partial-drop body
"$OUT/nettest" client --fake-server --port "$PORT" --token erin --seconds 12 --dynamic-hop --expect-reconnect > "$OUT/client4.log" 2>&1 || fail=1
stop_server
grep -q "partial body queued" "$OUT/server.log" || fail=1
grep -E "changing zone|dynamic|RELOCATED|ENTERED ZONE|client test" "$OUT/client4.log"

if [ $fail -eq 0 ]; then echo "ALL NET TESTS PASSED"; else echo "NET TESTS FAILED"; fi
exit $fail
