# Pairing a handheld with a browser account

`tt::net::DevicePairing` models the device side of the account service.
It has no network implementation, stock client hook or player-facing setup
option. The shipping executable does not include it. No game protocol, DC,
frame loop or default connection behavior changes.

## Integration contract

1. Keep one flow on the front-end owner thread. A future adapter must verify
   both links, queue requests asynchronously and deliver responses with the
   original request number. Assign one adapter per flow and detach it on exit.
2. Start with an empty JSON POST to `/v1/pair/start`. Supply the response
   fields `code`, `device` and integer `expiresIn` to `offer` as bounded
   views and an unsigned value after checking the JSON types and ranges.
3. On the Map-sized lower screen show only `code()` and `secondsLeft()`.
   Ask the player to sign in on their own browser and approve this device
   under Pair a device. Do not log the code or capture this screen.
4. Call `update` before drawing, using monotonic milliseconds. Send a
   `/v1/pair/redeem` POST containing only the device grant when requested.
   Only a verified 403 denial with the service's expected pending body
   maps to `pending`. Reject redirects, malformed or oversized responses,
   connection errors and all other failures via `failed`. Do not retry
   ambiguous outcomes. The player can explicitly start over.
5. On success pass the ticket to `approved`. The adapter must consume
   the borrowed ticket once over the authenticated game channel. A successful
   handoff alone does not establish that the game accepted the login.
   Never put a verified grant in `server.txt`, the stock play token,
   diagnostics, a request URL or a reconnect queue.
6. Erase request and response buffers, clear stale UI and cancel on B,
   suspension, link changes or leaving the panel. Abort pending work,
   including callbacks, before destroying either object. The server still
   expires unclaimed grants independently.

## Required before enabling on hardware

Both links need an audited TLS 1.3 implementation with X25519MLKEM768 and
TLS_AES_256_GCM_SHA384, trusted roots, a validated clock and certificate
and hostname checks. The stock raw game socket cannot carry verified
tickets. A verified game bridge, error UI, hardware memory measurements,
sleep tests and device crossplay are outstanding. No cryptography is
implemented here.

## Reproduce on a host

Run `bash tools/device_pairing_test/run.sh` for the sanitized state tests.
Set `DEVKITARM` for an additional ARM object compile. For the optional
contract test set `TT_WEB_ROOT` to the separate web checkout with the
account service dependencies and patched local backend prepared. Set
`NODE` to a Node 24 executable supporting the service primitives.

The contract fixture exchanges synthetic grants through an inherited
private socket pair. It calls the actual service in process, uses a fake
mailbox, and checks the two tickets against the isolated Python backend.
It opens no network listener and exercises no device TLS or game connection.
